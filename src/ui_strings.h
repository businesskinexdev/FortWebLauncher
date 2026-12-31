#pragma once

#include <string>

struct LangOption {
    const char* code;
    const wchar_t* label;
};

constexpr LangOption kLangOptions[] = {
    {"en", L"English"},
    {"es", L"Español"},
    {"pt", L"Português"},
    {"fr", L"Français"},
    {"de", L"Deutsch"},
    {"pl", L"Polski"},
    {"ru", L"Русский"},
    {"ar", L"العربية"},
    {"ja", L"日本語"},
    {"ko", L"한국어"},
};
constexpr int kLangOptionCount = static_cast<int>(sizeof(kLangOptions) / sizeof(kLangOptions[0]));

struct RegionOption {
    const char* code;
    const wchar_t* label;
};

constexpr RegionOption kRegionOptions[] = {
    {"eu", L"Europe"},
    {"na", L"North America"},
};
constexpr int kRegionOptionCount = static_cast<int>(sizeof(kRegionOptions) / sizeof(kRegionOptions[0]));

struct UiStrings {
    const wchar_t* searching;
    const wchar_t* desc1;
    const wchar_t* desc2;
    const wchar_t* disclaimer;
    const wchar_t* servers;
    const wchar_t* online;
    const wchar_t* offline;
    const wchar_t* checking;
    const wchar_t* launch;
    const wchar_t* running;
    const wchar_t* discord;
    const wchar_t* settings;
    const wchar_t* language;
    const wchar_t* experimental;
    const wchar_t* region;
    const wchar_t* music;
    const wchar_t* hideAfterLaunch;
    const wchar_t* openDir;
    const wchar_t* openAppData;
    const wchar_t* syncData;
    const wchar_t* checkUpdate;
    const wchar_t* checkingUpdate;
    const wchar_t* upToDate;
    const wchar_t* updateAvailablePrefix;
    const wchar_t* updateAvailableSuffix;
    const wchar_t* updateBtn;
    const wchar_t* downloadingPrefix;
    const wchar_t* updateNotConfigured;
    const wchar_t* updatesTitle;
    const wchar_t* currentVersion;
    const wchar_t* newVersion;
    const wchar_t* whatsNew;
    const wchar_t* noReleaseNotes;
    const wchar_t* downloadUpdate;
    const wchar_t* upToDateBadge;
    const wchar_t* career;
    const wchar_t* wins;
    const wchar_t* kills;
    const wchar_t* matches;
    const wchar_t* xp;
    const wchar_t* noStats;
    const wchar_t* savedSync;
    const wchar_t* savedNext;
};

inline const UiStrings& GetUiStrings(const std::string& lang) {
    static const UiStrings kEn{
        L"S E A R C H I N G",
        L"FortWeb is a fan-made version of old Season 1 Fortnite that runs right in your browser. Drop onto the classic island, build forts, and fight to be the last one standing.",
        L"Stay safe: the team will never ask for your password. The developer's account in the game is fortwebofficial.",
        L"FortWeb is a fan project. It is not made by, connected to, or approved by Epic Games.",
        L"SERVERS:", L"ONLINE", L"OFFLINE", L"CHECKING...",
        L"Launch", L"Running...", L"JOIN DISCORD", L"SETTINGS",
        L"LANGUAGE", L"EXPERIMENTAL", L"MATCHMAKING REGION", L"LAUNCHER MUSIC", L"Hide After Launch",
        L"Open Launcher Directory", L"Open AppData Folder", L"Sync Game Data", L"Check for Updates",
        L"Checking for updates...", L"Launcher is up to date.",
        L"Update v", L" available", L"UPDATE", L"Downloading update... ",
        L"Update server not set in version.h.",
        L"UPDATES", L"CURRENT VERSION", L"NEW VERSION", L"WHAT'S NEW",
        L"No release notes were provided for this version.", L"Download Update", L"UP TO DATE",
        L"CAREER", L"WINS", L"KILLS", L"MATCHES", L"XP",
        L"Launch and log in once to sync your career stats.",
        L"Region saved to FortWeb", L"Region saved — applies on next launch"
    };
    static const UiStrings kEs{
        L"B U S C A N D O",
        L"FortWeb es una versión hecha por fans del antiguo Fortnite Temporada 1 que funciona directo en tu navegador. Cae en la isla clásica, construye y lucha por ser el último en pie.",
        L"Mantente seguro: el equipo nunca te pedirá tu contraseña. La cuenta del desarrollador en el juego es fortwebofficial.",
        L"FortWeb es un proyecto de fans. No está hecho, conectado ni aprobado por Epic Games.",
        L"SERVIDORES:", L"EN LÍNEA", L"DESCONECTADO", L"COMPROBANDO...",
        L"Jugar", L"Ejecutando...", L"UNIRSE A DISCORD", L"AJUSTES",
        L"IDIOMA", L"EXPERIMENTAL", L"REGIÓN", L"MÚSICA DEL LAUNCHER", L"Ocultar al iniciar",
        L"Abrir carpeta del launcher", L"Abrir carpeta AppData", L"Sincronizar datos", L"Buscar actualizaciones",
        L"Buscando actualizaciones...", L"El launcher está actualizado.",
        L"Actualización v", L" disponible", L"ACTUALIZAR", L"Descargando... ",
        L"Servidor de actualización no configurado.",
        L"ACTUALIZACIONES", L"VERSIÓN ACTUAL", L"NUEVA VERSIÓN", L"NOVEDADES",
        L"No hay notas de la versión para esta actualización.", L"Descargar actualización", L"AL DÍA",
        L"CARRERA", L"VICTORIAS", L"BAJAS", L"PARTIDAS", L"XP",
        L"Inicia sesión en el juego una vez para sincronizar tus estadísticas.",
        L"Región guardada en FortWeb", L"Región guardada — se aplica al próximo inicio"
    };
    static const UiStrings kPt{
        L"P R O C U R A N D O",
        L"FortWeb é uma versão feita por fãs do antigo Fortnite Temporada 1 que roda direto no navegador. Pouse na ilha clássica, construa fortes e lute para ser o último de pé.",
        L"Fique seguro: a equipe nunca pedirá sua senha. A conta do desenvolvedor no jogo é fortwebofficial.",
        L"FortWeb é um projeto de fãs. Não é feito, afiliado ou aprovado pela Epic Games.",
        L"SERVIDORES:", L"ONLINE", L"OFFLINE", L"VERIFICANDO...",
        L"Jogar", L"Executando...", L"ENTRAR NO DISCORD", L"CONFIGURAÇÕES",
        L"IDIOMA", L"EXPERIMENTAL", L"REGIÃO", L"MÚSICA DO LAUNCHER", L"Ocultar ao iniciar",
        L"Abrir pasta do launcher", L"Abrir pasta AppData", L"Sincronizar dados", L"Verificar atualizações",
        L"Verificando atualizações...", L"O launcher está atualizado.",
        L"Atualização v", L" disponível", L"ATUALIZAR", L"Baixando... ",
        L"Servidor de atualização não configurado.",
        L"ATUALIZAÇÕES", L"VERSÃO ATUAL", L"NOVA VERSÃO", L"NOVIDADES",
        L"Nenhuma nota de lançamento fornecida para esta versão.", L"Baixar atualização", L"ATUALIZADO",
        L"CARREIRA", L"VITÓRIAS", L"ABATES", L"PARTIDAS", L"XP",
        L"Inicie o jogo e faça login uma vez para sincronizar suas estatísticas.",
        L"Região salva no FortWeb", L"Região salva — aplica no próximo início"
    };
    static const UiStrings kFr{
        L"R E C H E R C H E",
        L"FortWeb est une version créée par des fans de l'ancien Fortnite Saison 1 qui tourne directement dans le navigateur. Sautez sur l'île classique, construisez et soyez le dernier survivant.",
        L"Restez prudent : l'équipe ne demandera jamais votre mot de passe. Le compte du développeur en jeu est fortwebofficial.",
        L"FortWeb est un projet de fans. Il n'est ni créé, ni affilié, ni approuvé par Epic Games.",
        L"SERVEURS :", L"EN LIGNE", L"HORS LIGNE", L"VÉRIFICATION...",
        L"Lancer", L"En cours...", L"REJOINDRE DISCORD", L"PARAMÈTRES",
        L"LANGUE", L"EXPÉRIMENTAL", L"RÉGION", L"MUSIQUE DU LAUNCHER", L"Masquer au lancement",
        L"Ouvrir le dossier du launcher", L"Ouvrir le dossier AppData", L"Synchroniser les données", L"Rechercher des mises à jour",
        L"Recherche de mises à jour...", L"Le launcher est à jour.",
        L"Mise à jour v", L" disponible", L"METTRE À JOUR", L"Téléchargement... ",
        L"Serveur de mise à jour non configuré.",
        L"MISES À JOUR", L"VERSION ACTUELLE", L"NOUVELLE VERSION", L"NOUVEAUTÉS",
        L"Aucune note de version fournie pour cette mise à jour.", L"Télécharger la mise à jour", L"À JOUR",
        L"CARRIÈRE", L"VICTOIRES", L"ÉLIM.", L"PARTIES", L"XP",
        L"Lancez le jeu et connectez-vous une fois pour synchroniser vos stats.",
        L"Région enregistrée dans FortWeb", L"Région enregistrée — active au prochain lancement"
    };
    static const UiStrings kDe{
        L"S U C H E",
        L"FortWeb ist eine Fan-Version des alten Fortnite Saison 1 direkt im Browser. Lande auf der klassischen Insel, baue Forts und kämpfe als Letzter ums Überleben.",
        L"Bleib sicher: Das Team fragt niemals nach deinem Passwort. Der Entwickler-Account im Spiel ist fortwebofficial.",
        L"FortWeb ist ein Fan-Projekt. Es ist nicht von Epic Games erstellt, verbunden oder genehmigt.",
        L"SERVER:", L"ONLINE", L"OFFLINE", L"PRÜFE...",
        L"Starten", L"Läuft...", L"DISCORD BEITRETEN", L"EINSTELLUNGEN",
        L"SPRACHE", L"EXPERIMENTELL", L"REGION", L"LAUNCHER-MUSIK", L"Nach Start ausblenden",
        L"Launcher-Ordner öffnen", L"AppData-Ordner öffnen", L"Spieldaten synchronisieren", L"Nach Updates suchen",
        L"Suche nach Updates...", L"Launcher ist aktuell.",
        L"Update v", L" verfügbar", L"UPDATEN", L"Lade Update... ",
        L"Update-Server nicht konfiguriert.",
        L"UPDATES", L"AKTUELLE VERSION", L"NEUE VERSION", L"NEUERUNGEN",
        L"Keine Versionshinweise für dieses Update vorhanden.", L"Update herunterladen", L"AKTUELL",
        L"KARRIERE", L"SIEGE", L"KILLS", L"MATCHES", L"EP",
        L"Starte das Spiel und melde dich einmal an, um Stats zu synchronisieren.",
        L"Region in FortWeb gespeichert", L"Region gespeichert — gilt ab nächstem Start"
    };
    static const UiStrings kPl{
        L"S Z U K A N I E",
        L"FortWeb to fanowska wersja starego Fortnite Sezonu 1 działająca w przeglądarce. Wyląduj na klasycznej wyspie, buduj forty i zostań ostatnim przy życiu.",
        L"Uważaj: zespół nigdy nie poprosi o twoje hasło. Konto twórcy w grze to fortwebofficial.",
        L"FortWeb to projekt fanowski. Nie jest stworzony, powiązany ani zatwierdzony przez Epic Games.",
        L"SERWERY:", L"ONLINE", L"OFFLINE", L"SPRAWDZANIE...",
        L"Uruchom", L"Uruchomiono...", L"DOŁĄCZ DO DISCORDA", L"USTAWIENIA",
        L"JĘZYK", L"EKSPERYMENTALNE", L"REGION", L"MUZYKA LAUNCHERA", L"Ukryj po uruchomieniu",
        L"Otwórz folder launchera", L"Otwórz folder AppData", L"Synchronizuj dane gry", L"Sprawdź aktualizacje",
        L"Sprawdzanie aktualizacji...", L"Launcher jest aktualny.",
        L"Aktualizacja v", L" dostępna", L"AKTUALIZUJ", L"Pobieranie... ",
        L"Serwer aktualizacji nie jest ustawiony.",
        L"AKTUALIZACJE", L"OBECNA WERSJA", L"NOWA WERSJA", L"CO NOWEGO",
        L"Brak opisu zmian dla tej aktualizacji.", L"Pobierz aktualizację", L"AKTUALNA",
        L"KARIERA", L"WYGRANE", L"ZABÓJSTWA", L"MECZE", L"PD",
        L"Uruchom grę i zaloguj się raz, aby zsynchronizować statystyki.",
        L"Region zapisany w FortWeb", L"Region zapisany — zadziała po uruchomieniu"
    };
    static const UiStrings kRu{
        L"П О И С К",
        L"FortWeb — фанатская версия старого Fortnite 1-го сезона прямо в браузере. Высаживайся на классический остров, стройся и останься последним выжившим.",
        L"Будь осторожен: команда никогда не попросит твой пароль. Аккаунт разработчика в игре — fortwebofficial.",
        L"FortWeb — фанатский проект. Он не создан, не связан и не одобрен Epic Games.",
        L"СЕРВЕРЫ:", L"ОНЛАЙН", L"ОФФЛАЙН", L"ПРОВЕРКА...",
        L"Запуск", L"Запущено...", L"DISCORD СЕРВЕР", L"НАСТРОЙКИ",
        L"ЯЗЫК", L"ЭКСПЕРИМЕНТАЛЬНО", L"РЕГИОН ПОДБОРА", L"МУЗЫКА ЛАУНЧЕРА", L"Скрывать после запуска",
        L"Открыть папку лаунчера", L"Открыть папку AppData", L"Синхронизировать данные", L"Проверить обновления",
        L"Проверка обновлений...", L"Установлена последняя версия.",
        L"Обновление v", L" доступно", L"ОБНОВИТЬ", L"Загрузка... ",
        L"Сервер обновлений не настроен.",
        L"ОБНОВЛЕНИЯ", L"ТЕКУЩАЯ ВЕРСИЯ", L"НОВАЯ ВЕРСИЯ", L"ЧТО НОВОГО",
        L"Описание изменений для этой версии не указано.", L"Скачать обновление", L"АКТУАЛЬНО",
        L"КАРЬЕРА", L"ПОБЕДЫ", L"УБИЙСТВА", L"МАТЧИ", L"XP",
        L"Войди в игру один раз для синхронизации статистики.",
        L"Регион сохранён в FortWeb", L"Регион сохранён — применится при запуске"
    };
    static const UiStrings kAr{
        L"جارٍ البحث",
        L"FortWeb هي نسخة من صنع المعجبين من فورتنايت الموسم الأول تعمل مباشرة في المتصفح. اهبط على الجزيرة الكلاسيكية وابنِ الحصون وكن آخر الناجين.",
        L"ابقَ آمناً: لن يطلب الفريق كلمة مرورك أبداً. حساب المطور في اللعبة هو fortwebofficial.",
        L"FortWeb مشروع معجبين. غير مرتبط أو معتمد من قبل Epic Games.",
        L"الخوادم:", L"متصل", L"غير متصل", L"جارٍ الفحص...",
        L"تشغيل", L"قيد التشغيل...", L"انضم إلى ديسكورد", L"الإعدادات",
        L"اللغة", L"تجريبي", L"منطقة اللعب", L"موسيقى المشغّل", L"إخفاء بعد التشغيل",
        L"فتح مجلد المشغّل", L"فتح مجلد AppData", L"مزامنة بيانات اللعبة", L"التحقق من التحديثات",
        L"جارٍ التحقق...", L"المشغّل محدّث لآخر إصدار.",
        L"تحديث v", L" متاح", L"تحديث", L"جارٍ التنزيل... ",
        L"خادم التحديث غير مضبوط.",
        L"التحديثات", L"الإصدار الحالي", L"الإصدار الجديد", L"ما الجديد",
        L"لم يتم توفير ملاحظات لهذا الإصدار.", L"تنزيل التحديث", L"محدّث",
        L"المسيرة", L"الانتصارات", L"التصفيات", L"المباريات", L"XP",
        L"شغّل اللعبة وسجّل الدخول مرة واحدة لمزامنة إحصائياتك.",
        L"تم حفظ المنطقة في FortWeb", L"تم الحفظ — يُطبّق عند التشغيل القادم"
    };
    static const UiStrings kJa{
        L"検 索 中",
        L"FortWebはブラウザで動作するファンメイドの初期シーズン1フォートナイトです。クラシックな島に降り立ち、建築して最後の1人を目指そう。",
        L"安全のために：運営がパスワードを聞くことは絶対にありません。開発者のゲーム内アカウントは fortwebofficial です。",
        L"FortWebはファンプロジェクトです。Epic Gamesとは関係ありません。",
        L"サーバー:", L"オンライン", L"オフライン", L"確認中...",
        L"起動", L"実行中...", L"DISCORDに参加", L"設定",
        L"言語", L"試験的 (EXPERIMENTAL)", L"マッチメイキング地域", L"ランチャー音楽", L"起動後に非表示",
        L"ランチャーのフォルダを開く", L"AppDataフォルダを開く", L"ゲームデータを同期", L"アップデートを確認",
        L"確認中...", L"最新バージョンです。",
        L"アップデート v", L" 利用可能", L"更新", L"ダウンロード中... ",
        L"更新サーバーが未設定です。",
        L"アップデート", L"現在のバージョン", L"新しいバージョン", L"更新内容",
        L"このバージョンのリリースノートはありません。", L"アップデートをダウンロード", L"最新",
        L"キャリア", L"勝利", L"撃破", L"マッチ", L"XP",
        L"一度起動してログインすると戦績が同期されます。",
        L"地域をFortWebに保存しました", L"保存完了 — 次回起動時に適用されます"
    };
    static const UiStrings kKo{
        L"검 색 중",
        L"FortWeb은 브라우저에서 실행되는 팬메이드 시즌 1 포트나이트입니다. 클래식 섬에 착지해 요새를 짓고 최후의 1인이 되세요.",
        L"주의: 운영팀은 절대 비밀번호를 요구하지 않습니다. 개발자의 게임 내 계정은 fortwebofficial 입니다.",
        L"FortWeb은 팬 프로젝트이며 Epic Games와 관련이 없습니다.",
        L"서버:", L"온라인", L"오프라인", L"확인 중...",
        L"실행", L"실행 중...", L"디스코드 참여", L"설정",
        L"언어", L"실험적 (EXPERIMENTAL)", L"매치메이킹 지역", L"런처 음악", L"실행 후 숨기기",
        L"런처 폴더 열기", L"AppData 폴더 열기", L"게임 데이터 동기화", L"업데이트 확인",
        L"확인 중...", L"최신 버전입니다.",
        L"업데이트 v", L" 사용 가능", L"업데이트", L"다운로드 중... ",
        L"업데이트 서버가 설정되지 않았습니다.",
        L"업데이트", L"현재 버전", L"새 버전", L"변경 사항",
        L"이 버전에 대한 업데이트 노트가 없습니다.", L"업데이트 다운로드", L"최신",
        L"커리어", L"승리", L"처치", L"매치", L"XP",
        L"한 번 실행하고 로그인하면 전적이 동기화됩니다.",
        L"지역이 FortWeb에 저장됨", L"저장됨 — 다음 실행 시 적용"
    };

    if (lang == "es") return kEs;
    if (lang == "pt") return kPt;
    if (lang == "fr") return kFr;
    if (lang == "de") return kDe;
    if (lang == "pl") return kPl;
    if (lang == "ru") return kRu;
    if (lang == "ar") return kAr;
    if (lang == "ja") return kJa;
    if (lang == "ko") return kKo;
    return kEn;
}

inline const wchar_t* GetLangDisplayName(const std::string& code) {
    for (int i = 0; i < kLangOptionCount; ++i) {
        if (code == kLangOptions[i].code) return kLangOptions[i].label;
    }
    return L"English";
}

inline std::wstring GetRegionDisplayName(const std::string& code) {
    for (int i = 0; i < kRegionOptionCount; ++i) {
        if (code == kRegionOptions[i].code) return kRegionOptions[i].label;
    }
    if (code.empty()) return L"Europe";
    std::wstring w;
    for (char c : code) w.push_back(static_cast<wchar_t>(c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c));
    return w;
}
