#include "Lang.h"

namespace
{
    Language g_lang = Language::English;

    constexpr const wchar_t* kRegKey = L"Software\\HWIDChecker";
    constexpr const wchar_t* kRegValue = L"Language";

    // Columns: English, French, Chinese (Simplified), Portuguese (Brazil), Russian.
    struct Row { const wchar_t* t[static_cast<int>(Language::Count)]; };

    const Row kTable[static_cast<int>(Str::Count)] =
    {
        /* TabAll */          { L"All", L"Tout", L"全部", L"Todos", L"Все" },
        /* TabGames */        { L"Games", L"Jeux", L"游戏", L"Jogos", L"Игры" },
        /* TabSettings */     { L"Settings", L"Paramètres", L"设置", L"Configurações", L"Настройки" },
        /* SecIdentifiers */  { L"IDENTIFIERS", L"IDENTIFIANTS", L"标识符", L"IDENTIFICADORES", L"ИДЕНТИФИКАТОРЫ" },
        /* SecGames */        { L"GAME PROFILES", L"PROFILS DE JEU", L"游戏配置", L"PERFIS DE JOGO", L"ПРОФИЛИ ИГР" },
        /* SecPreferences */  { L"PREFERENCES", L"PRÉFÉRENCES", L"偏好设置", L"PREFERÊNCIAS", L"ПАРАМЕТРЫ" },
        /* Subtitle */        { L"Hardware identifier viewer", L"Visionneuse d'identifiants matériels",
                                L"硬件标识符查看器", L"Visualizador de identificadores de hardware",
                                L"Просмотр идентификаторов оборудования" },
        /* Administrator */   { L"ADMINISTRATOR", L"ADMINISTRATEUR", L"管理员", L"ADMINISTRADOR", L"АДМИНИСТРАТОР" },
        /* DeselectAll */     { L"DESELECT ALL", L"TOUT DÉSÉLECTIONNER", L"取消全选", L"DESMARCAR TUDO", L"СНЯТЬ ВСЕ" },
        /* SelectAll */       { L"SELECT ALL", L"TOUT SÉLECTIONNER", L"全选", L"SELECIONAR TUDO", L"ВЫБРАТЬ ВСЕ" },
        /* Regenerate */      { L"REGENERATE", L"RÉGÉNÉRER", L"重新生成", L"REGERAR", L"СОЗДАТЬ ЗАНОВО" },
        /* ApplySelected */   { L"APPLY SELECTED", L"APPLIQUER LA SÉLECTION", L"应用所选", L"APLICAR SELECIONADOS", L"ПРИМЕНИТЬ ВЫБРАННОЕ" },
        /* RestoreOriginal */ { L"RESTORE ORIGINAL", L"RESTAURER L'ORIGINAL", L"恢复原始值", L"RESTAURAR ORIGINAL", L"ВОССТАНОВИТЬ" },
        /* SaveBaseline */    { L"SAVE BASELINE", L"ENREGISTRER LA RÉFÉRENCE", L"保存基准", L"SALVAR BASE", L"СОХРАНИТЬ ЭТАЛОН" },
        /* Refresh */         { L"REFRESH", L"ACTUALISER", L"刷新", L"ATUALIZAR", L"ОБНОВИТЬ" },
        /* Reading */         { L"Reading hardware identifiers...", L"Lecture des identifiants matériels...",
                                L"正在读取硬件标识符...", L"Lendo identificadores de hardware...",
                                L"Чтение идентификаторов оборудования..." },
        /* LoadedCategories */{ L"Loaded %d of %d sections", L"%d sections sur %d chargées",
                                L"已加载 %d / %d 个分区", L"%d de %d seções carregadas",
                                L"Загружено разделов: %d из %d" },
        /* Log */             { L"LOG", L"JOURNAL", L"日志", L"REGISTRO", L"ЖУРНАЛ" },
        /* KernelDriver */    { L"Kernel driver", L"Pilote noyau", L"内核驱动", L"Driver de kernel", L"Драйвер ядра" },
        /* UserModeOnly */    { L"User mode only", L"Mode utilisateur uniquement", L"仅用户模式", L"Somente modo de usuário", L"Только пользовательский режим" },
        /* ValuesFmt */       { L"  \x2022  %d values", L"  \x2022  %d valeurs", L"  \x2022  %d 个值", L"  \x2022  %d valores", L"  \x2022  значений: %d" },
        /* AddGame */         { L"+  ADD GAME", L"+  AJOUTER UN JEU", L"+  添加游戏", L"+  ADICIONAR JOGO", L"+  ДОБАВИТЬ ИГРУ" },
        /* NoGames */         { L"No games added yet", L"Aucun jeu ajouté", L"尚未添加游戏", L"Nenhum jogo adicionado", L"Игры еще не добавлены" },
        /* NoGamesDesc */     { L"Add a game to keep a dedicated identifier profile for it.",
                                L"Ajoutez un jeu pour lui associer un profil d'identifiants dédié.",
                                L"添加游戏即可为其保留专用的标识符配置。",
                                L"Adicione um jogo para manter um perfil de identificadores dedicado a ele.",
                                L"Добавьте игру, чтобы хранить для нее отдельный профиль идентификаторов." },
        /* SetStartTitle */   { L"Start with Windows", L"Démarrer avec Windows", L"随 Windows 启动", L"Iniciar com o Windows", L"Запускать вместе с Windows" },
        /* SetStartDesc */    { L"Launch HWID Checker automatically when you sign in.",
                                L"Lancer HWID Checker automatiquement à l'ouverture de session.",
                                L"登录时自动启动 HWID Checker。",
                                L"Abrir o HWID Checker automaticamente ao entrar.",
                                L"Автоматически запускать HWID Checker при входе в систему." },
        /* SetBackupTitle */  { L"Back up before applying", L"Sauvegarder avant d'appliquer", L"应用前备份", L"Fazer backup antes de aplicar", L"Резервная копия перед применением" },
        /* SetBackupDesc */   { L"Save the original identifiers before any change is made.",
                                L"Enregistrer les identifiants d'origine avant toute modification.",
                                L"在进行任何更改之前保存原始标识符。",
                                L"Salvar os identificadores originais antes de qualquer alteração.",
                                L"Сохранять исходные идентификаторы перед любым изменением." },
        /* SetUpdatesTitle */ { L"Check for updates", L"Rechercher des mises à jour", L"检查更新", L"Verificar atualizações", L"Проверять обновления" },
        /* SetUpdatesDesc */  { L"Look for a newer version every time the app starts.",
                                L"Rechercher une version plus récente à chaque démarrage.",
                                L"每次启动应用时检查是否有新版本。",
                                L"Procurar uma versão mais recente toda vez que o app iniciar.",
                                L"Искать новую версию при каждом запуске приложения." },
        /* SetNotifyTitle */  { L"Show notifications", L"Afficher les notifications", L"显示通知", L"Mostrar notificações", L"Показывать уведомления" },
        /* SetNotifyDesc */   { L"Display a notification when an operation finishes.",
                                L"Afficher une notification à la fin d'une opération.",
                                L"操作完成时显示通知。",
                                L"Exibir uma notificação quando uma operação terminar.",
                                L"Показывать уведомление по завершении операции." },
        /* SetLogTitle */     { L"Keep log history", L"Conserver l'historique du journal", L"保留日志历史", L"Manter histórico do registro", L"Сохранять историю журнала" },
        /* SetLogDesc */      { L"Store the activity log between sessions.",
                                L"Conserver le journal d'activité entre les sessions.",
                                L"在多次会话之间保存活动日志。",
                                L"Armazenar o registro de atividades entre sessões.",
                                L"Хранить журнал действий между сеансами." },
        /* LanguageTitle */   { L"Language", L"Langue", L"语言", L"Idioma", L"Язык" },
        /* LanguageDesc */    { L"Choose the language of the interface.",
                                L"Choisissez la langue de l'interface.",
                                L"选择界面语言。",
                                L"Escolha o idioma da interface.",
                                L"Выберите язык интерфейса." },
        /* BaselineTitle */   { L"Save baseline", L"Enregistrer la référence", L"保存基准", L"Salvar base", L"Сохранить эталон" },
        /* BaselineAsk */     { L"Replace the saved baseline with the values currently shown?\n\n"
                                L"Later runs compare against it and flag any value that differs. "
                                L"Only do this when you trust the current values (for example on a clean install).",
                                L"Remplacer la référence enregistrée par les valeurs actuellement affichées ?\n\n"
                                L"Les analyses suivantes la comparent aux valeurs lues et signalent toute différence. "
                                L"Ne le faites que si vous faites confiance aux valeurs actuelles (par exemple après une installation propre).",
                                L"要用当前显示的值替换已保存的基准吗？\n\n"
                                L"之后的检测会与其对比，并标记任何不同的值。"
                                L"仅在您信任当前值时执行此操作（例如全新安装后）。",
                                L"Substituir a base salva pelos valores exibidos atualmente?\n\n"
                                L"As próximas execuções comparam com ela e sinalizam qualquer valor diferente. "
                                L"Faça isso apenas quando confiar nos valores atuais (por exemplo, em uma instalação limpa).",
                                L"Заменить сохраненный эталон значениями, показанными сейчас?\n\n"
                                L"При следующих запусках значения сравниваются с ним, и любое отличие помечается. "
                                L"Делайте это, только если доверяете текущим значениям (например, после чистой установки)." },
        /* BaselineFail */    { L"The baseline could not be saved.", L"La référence n'a pas pu être enregistrée.",
                                L"无法保存基准。", L"Não foi possível salvar a base.", L"Не удалось сохранить эталон." },
        /* ApplyTitle */      { L"Apply selected", L"Appliquer la sélection", L"应用所选", L"Aplicar selecionados", L"Применить выбранное" },
        /* ApplyNothing */    { L"Nothing to apply: no selected card has a CHANGED value that differs from ORIGINAL.",
                                L"Rien à appliquer : aucune carte sélectionnée n'a de valeur CHANGED différente de ORIGINAL.",
                                L"没有可应用的内容：所选卡片中没有与 ORIGINAL 不同的 CHANGED 值。",
                                L"Nada a aplicar: nenhum cartão selecionado tem um valor CHANGED diferente de ORIGINAL.",
                                L"Нечего применять: ни у одной выбранной карточки нет значения CHANGED, отличного от ORIGINAL." },
        /* ApplyCollected */  { L"Collected CHANGED values for the selected cards (not applied):\n",
                                L"Valeurs CHANGED collectées pour les cartes sélectionnées (non appliquées) :\n",
                                L"已收集所选卡片的 CHANGED 值（未应用）：\n",
                                L"Valores CHANGED coletados para os cartões selecionados (não aplicados):\n",
                                L"Собраны значения CHANGED для выбранных карточек (не применены):\n" },
        /* RestoreTitle */    { L"Restore original", L"Restaurer l'original", L"恢复原始值", L"Restaurar original", L"Восстановить исходные" },
        /* RestoreNothing */  { L"Nothing to restore: no network adapter has a MAC address override.\n\n"
                                L"This tool only undoes MAC overrides. It does not write MachineGuid, Product ID, computer name, "
                                L"or any serial number. If a value shows as changed, compare it with the baseline (SAVE BASELINE).",
                                L"Rien à restaurer : aucune carte réseau n'a d'adresse MAC remplacée.\n\n"
                                L"Cet outil n'annule que les remplacements d'adresse MAC. Il n'écrit ni MachineGuid, ni ID de produit, ni nom d'ordinateur, "
                                L"ni aucun numéro de série. Si une valeur apparaît modifiée, comparez-la à la référence (ENREGISTRER LA RÉFÉRENCE).",
                                L"没有可恢复的内容：没有网络适配器设置了 MAC 地址覆盖。\n\n"
                                L"此工具仅撤销 MAC 覆盖，不会写入 MachineGuid、产品 ID、计算机名或任何序列号。"
                                L"如果某个值显示已更改，请将其与基准对比（保存基准）。",
                                L"Nada a restaurar: nenhum adaptador de rede tem substituição de endereço MAC.\n\n"
                                L"Esta ferramenta apenas desfaz substituições de MAC. Ela não grava MachineGuid, ID do produto, nome do computador "
                                L"nem qualquer número de série. Se um valor aparecer alterado, compare-o com a base (SALVAR BASE).",
                                L"Нечего восстанавливать: ни у одного сетевого адаптера нет переопределения MAC-адреса.\n\n"
                                L"Эта программа отменяет только переопределения MAC. Она не записывает MachineGuid, Product ID, имя компьютера "
                                L"или серийные номера. Если значение выглядит измененным, сравните его с эталоном (СОХРАНИТЬ ЭТАЛОН)." },
        /* RestoreFound */    { L"These adapters have a MAC address override:\n",
                                L"Ces cartes ont une adresse MAC remplacée :\n",
                                L"以下适配器设置了 MAC 地址覆盖：\n",
                                L"Estes adaptadores têm substituição de endereço MAC:\n",
                                L"У этих адаптеров есть переопределение MAC-адреса:\n" },
        /* RestoreAsk */      { L"Remove the overrides? Each adapter restarts and goes back to its hardware address "
                                L"(you may lose the network connection for a few seconds).",
                                L"Supprimer les remplacements ? Chaque carte redémarre et retrouve son adresse matérielle "
                                L"(la connexion réseau peut être coupée quelques secondes).",
                                L"要移除这些覆盖吗？每个适配器都会重启并恢复其硬件地址（网络连接可能中断数秒）。",
                                L"Remover as substituições? Cada adaptador reinicia e volta ao seu endereço de hardware "
                                L"(você pode perder a conexão de rede por alguns segundos).",
                                L"Удалить переопределения? Каждый адаптер перезапустится и вернется к аппаратному адресу "
                                L"(сетевое подключение может пропасть на несколько секунд)." },
        /* Ok */              { L"OK", L"OK", L"成功", L"OK", L"ОК" },
        /* Failed */          { L"FAILED", L"ÉCHEC", L"失败", L"FALHOU", L"ОШИБКА" },
    };
}

namespace Lang
{
    static void Save()
    {
        HKEY key = nullptr;
        if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key, nullptr) == ERROR_SUCCESS)
        {
            const DWORD v = static_cast<DWORD>(g_lang);
            RegSetValueExW(key, kRegValue, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&v), sizeof(v));
            RegCloseKey(key);
        }
    }

    void Init()
    {
        DWORD v = 0, size = sizeof(v), type = 0;
        if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, kRegValue, RRF_RT_REG_DWORD, &type, &v, &size) == ERROR_SUCCESS &&
            v < static_cast<DWORD>(Language::Count))
        {
            g_lang = static_cast<Language>(v);
            return;
        }

        // First run: follow the system UI language when it is one of ours.
        switch (PRIMARYLANGID(GetUserDefaultUILanguage()))
        {
        case LANG_FRENCH:     g_lang = Language::French;     break;
        case LANG_CHINESE:    g_lang = Language::Chinese;    break;
        case LANG_PORTUGUESE: g_lang = Language::Portuguese; break;
        case LANG_RUSSIAN:    g_lang = Language::Russian;    break;
        default:              g_lang = Language::English;    break;
        }
    }

    Language Current() { return g_lang; }

    void Set(Language l)
    {
        g_lang = l;
        Save();
    }

    const wchar_t* Name(Language l)
    {
        static const wchar_t* const names[] = { L"English", L"Français", L"简体中文", L"Português (Brasil)", L"Русский" };
        return names[static_cast<int>(l)];
    }

    const wchar_t* T(Str id)
    {
        return kTable[static_cast<int>(id)].t[static_cast<int>(g_lang)];
    }
}
