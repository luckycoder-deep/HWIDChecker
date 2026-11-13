// Display-time translation of the data-driven UI text (card titles, categories, origins, findings, log lines ...).
//
// The program logic keeps working with the English strings (they are used as keys), and the text is translated
// only when it is drawn. An entry is the English text followed by French, Chinese, Portuguese (Brazil), Russian.
// "{}" in the English text matches any part of the string (a value, a date, a count); the translations refer to
// those parts as {0}, {1}, ... in order. Text without a match is shown unchanged.

#include "Lang.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace
{
    struct Entry
    {
        const wchar_t* en;
        const wchar_t* t[4];   // fr, zh, pt-BR, ru
    };

    const Entry kEntries[] =
    {
        // ---- card labels
        { L"ORIGINAL",   { L"ORIGINAL", L"原始值", L"ORIGINAL", L"ИСХОДНОЕ" } },
        { L"CHANGED",    { L"MODIFIÉ", L"已更改", L"ALTERADO", L"ИЗМЕНЕНО" } },
        { L"CHANGEABLE", { L"MODIFIABLE", L"可更改", L"ALTERÁVEL", L"ИЗМЕНЯЕМОЕ" } },
        { L"SOURCES",    { L"SOURCES", L"来源", L"FONTES", L"ИСТОЧНИКИ" } },
        { L"{} FLAG",    { L"{0} ALERTE", L"{0} 个标记", L"{0} ALERTA", L"ФЛАГОВ: {0}" } },
        { L"{} FLAGS",   { L"{0} ALERTES", L"{0} 个标记", L"{0} ALERTAS", L"ФЛАГОВ: {0}" } },
        { L"kernel: n/a",{ L"noyau : n/d", L"内核：无", L"kernel: n/d", L"ядро: н/д" } },
        { L"kernel: {}", { L"noyau : {0}", L"内核：{0}", L"kernel: {0}", L"ядро: {0}" } },

        // ---- left menu
        { L"Hardware Sections", { L"Sections matérielles", L"硬件分类", L"Seções de hardware", L"Разделы оборудования" } },
        { L"All",                { L"Tout", L"全部", L"Todos", L"Все" } },
        { L"Disk Drives",        { L"Disques", L"磁盘驱动器", L"Unidades de disco", L"Диски" } },
        { L"Motherboard",        { L"Carte mère", L"主板", L"Placa-mãe", L"Материнская плата" } },
        { L"Chassis",            { L"Châssis", L"机箱", L"Chassi", L"Корпус" } },
        { L"System Information", { L"Informations système", L"系统信息", L"Informações do sistema", L"Сведения о системе" } },
        { L"RAM Modules",        { L"Modules RAM", L"内存条", L"Módulos de RAM", L"Модули ОЗУ" } },
        { L"CPU",                { L"CPU", L"处理器 (CPU)", L"CPU", L"ЦП" } },
        { L"TPM Modules",        { L"Modules TPM", L"TPM 模块", L"Módulos TPM", L"Модули TPM" } },
        { L"GPU Info",           { L"Infos GPU", L"显卡信息", L"Informações da GPU", L"Сведения о GPU" } },
        { L"Monitor Information",{ L"Informations moniteur", L"显示器信息", L"Informações do monitor", L"Сведения о мониторе" } },
        { L"Network Adapters (NIC's)", { L"Cartes réseau (NIC)", L"网络适配器 (NIC)", L"Adaptadores de rede (NIC)", L"Сетевые адаптеры (NIC)" } },
        { L"ARP Info/Cache",     { L"Infos / cache ARP", L"ARP 信息 / 缓存", L"Info / cache ARP", L"Сведения / кэш ARP" } },

        // ---- card titles and subtitles
        { L"MAC Address",             { L"Adresse MAC", L"MAC 地址", L"Endereço MAC", L"MAC-адрес" } },
        { L"MAC Address (current)",   { L"Adresse MAC (actuelle)", L"MAC 地址（当前）", L"Endereço MAC (atual)", L"MAC-адрес (текущий)" } },
        { L"MAC Address (permanent)", { L"Adresse MAC (permanente)", L"MAC 地址（永久）", L"Endereço MAC (permanente)", L"MAC-адрес (постоянный)" } },
        { L"Volume Serial Number",    { L"Numéro de série du volume", L"卷序列号", L"Número de série do volume", L"Серийный номер тома" } },
        { L"Physical Disk {}",        { L"Disque physique {0}", L"物理磁盘 {0}", L"Disco físico {0}", L"Физический диск {0}" } },
        { L"Computer Name",           { L"Nom de l'ordinateur", L"计算机名", L"Nome do computador", L"Имя компьютера" } },
        { L"Windows Product ID",      { L"ID de produit Windows", L"Windows 产品 ID", L"ID do produto do Windows", L"Код продукта Windows" } },
        { L"System (UUID)",           { L"Système (UUID)", L"系统 (UUID)", L"Sistema (UUID)", L"Система (UUID)" } },
        { L"Processor",               { L"Processeur", L"处理器", L"Processador", L"Процессор" } },
        { L"Windows installation identifier", { L"Identifiant d'installation de Windows", L"Windows 安装标识符", L"Identificador de instalação do Windows", L"Идентификатор установки Windows" } },
        { L"System information identifier",   { L"Identifiant des informations système", L"系统信息标识符", L"Identificador das informações do sistema", L"Идентификатор сведений о системе" } },
        { L"Baseboard serial number", { L"Numéro de série de la carte mère", L"主板序列号", L"Número de série da placa-mãe", L"Серийный номер материнской платы" } },
        { L"SMBIOS system UUID",      { L"UUID système SMBIOS", L"SMBIOS 系统 UUID", L"UUID do sistema SMBIOS", L"Системный UUID SMBIOS" } },
        { L"System serial number",    { L"Numéro de série du système", L"系统序列号", L"Número de série do sistema", L"Серийный номер системы" } },
        { L"Chassis Serial Number",   { L"Numéro de série du châssis", L"机箱序列号", L"Número de série do chassi", L"Серийный номер корпуса" } },
        { L"Chassis Asset Tag",       { L"Étiquette d'inventaire du châssis", L"机箱资产标签", L"Etiqueta de patrimônio do chassi", L"Инвентарный номер корпуса" } },
        { L"System Serial Number",    { L"Numéro de série du système", L"系统序列号", L"Número de série do sistema", L"Серийный номер системы" } },
        { L"Windows Serial Number",   { L"Numéro de série de Windows", L"Windows 序列号", L"Número de série do Windows", L"Серийный номер Windows" } },
        { L"Windows Install Date",    { L"Date d'installation de Windows", L"Windows 安装日期", L"Data de instalação do Windows", L"Дата установки Windows" } },
        { L"SQM Machine ID",          { L"ID machine SQM", L"SQM 机器 ID", L"ID da máquina SQM", L"ID компьютера SQM" } },
        { L"RAM Serial Number",       { L"Numéro de série de la RAM", L"内存序列号", L"Número de série da RAM", L"Серийный номер ОЗУ" } },
        { L"RAM Part Number",         { L"Référence de la RAM", L"内存部件号", L"Número de peça da RAM", L"Партномер ОЗУ" } },
        { L"CPU Unique ID",           { L"ID unique du CPU", L"CPU 唯一 ID", L"ID exclusivo da CPU", L"Уникальный ID ЦП" } },
        { L"TPM Manufacturer Version",{ L"Version du fabricant TPM", L"TPM 厂商版本", L"Versão do fabricante do TPM", L"Версия производителя TPM" } },
        { L"TPM Manufacturer ID",     { L"ID du fabricant TPM", L"TPM 厂商 ID", L"ID do fabricante do TPM", L"ID производителя TPM" } },
        { L"TPM Spec Version",        { L"Version de spécification TPM", L"TPM 规范版本", L"Versão da especificação do TPM", L"Версия спецификации TPM" } },
        { L"GPU PNP Device ID",       { L"ID de périphérique PNP du GPU", L"GPU PNP 设备 ID", L"ID de dispositivo PNP da GPU", L"PNP-идентификатор GPU" } },
        { L"GPU Processor",           { L"Processeur du GPU", L"GPU 处理器", L"Processador da GPU", L"Процессор GPU" } },
        { L"Monitor Serial Number (EDID)", { L"Numéro de série du moniteur (EDID)", L"显示器序列号 (EDID)", L"Número de série do monitor (EDID)", L"Серийный номер монитора (EDID)" } },
        { L"Monitor Product Code (EDID)",  { L"Code produit du moniteur (EDID)", L"显示器产品代码 (EDID)", L"Código do produto do monitor (EDID)", L"Код продукта монитора (EDID)" } },
        { L"Monitor Instance ID",     { L"ID d'instance du moniteur", L"显示器实例 ID", L"ID de instância do monitor", L"ID экземпляра монитора" } },
        { L"Hardware Profile GUID",   { L"GUID du profil matériel", L"硬件配置文件 GUID", L"GUID do perfil de hardware", L"GUID профиля оборудования" } },
        { L"Windows hardware profile",{ L"Profil matériel Windows", L"Windows 硬件配置文件", L"Perfil de hardware do Windows", L"Профиль оборудования Windows" } },
        { L"ARP Entry MAC",           { L"MAC d'entrée ARP", L"ARP 条目 MAC", L"MAC da entrada ARP", L"MAC записи ARP" } },

        // ---- origin of a value and reading methods
        { L"Kernel driver", { L"Pilote noyau", L"内核驱动", L"Driver de kernel", L"Драйвер ядра" } },
        { L"User mode",     { L"Mode utilisateur", L"用户模式", L"Modo de usuário", L"Пользовательский режим" } },
        { L"{} (user mode)",{ L"{0} (mode utilisateur)", L"{0}（用户模式）", L"{0} (modo de usuário)", L"{0} (пользовательский режим)" } },
        { L"{} (process)",  { L"{0} (processus)", L"{0}（进程）", L"{0} (processo)", L"{0} (процесс)" } },
        { L"Kernel: {}",    { L"Noyau : {0}", L"内核：{0}", L"Kernel: {0}", L"Ядро: {0}" } },
        { L"{} (pending rename)", { L"{0} (renommage en attente)", L"{0}（待重命名）", L"{0} (renomeação pendente)", L"{0} (ожидает переименования)" } },
        { L"Registry NetworkAddress override", { L"Remplacement NetworkAddress du registre", L"注册表 NetworkAddress 覆盖", L"Substituição NetworkAddress do registro", L"Переопределение NetworkAddress в реестре" } },

        // ---- reasons shown when a method returned nothing
        { L"(not reported)",     { L"(non communiqué)", L"（未报告）", L"(não informado)", L"(не сообщается)" } },
        { L"not reported",       { L"non communiqué", L"未报告", L"não informado", L"не сообщается" } },
        { L"WMI unavailable",    { L"WMI indisponible", L"WMI 不可用", L"WMI indisponível", L"WMI недоступен" } },
        { L"PowerShell unavailable", { L"PowerShell indisponible", L"PowerShell 不可用", L"PowerShell indisponível", L"PowerShell недоступен" } },
        { L"Storage namespace unavailable", { L"Espace de noms de stockage indisponible", L"存储命名空间不可用", L"Namespace de armazenamento indisponível", L"Пространство имен хранилища недоступно" } },
        { L"IOCTL failed (not an ATA device?)", { L"Échec d'IOCTL (pas un périphérique ATA ?)", L"IOCTL 失败（不是 ATA 设备？）", L"IOCTL falhou (não é um dispositivo ATA?)", L"Сбой IOCTL (это не ATA-устройство?)" } },
        { L"IOCTL failed",       { L"Échec d'IOCTL", L"IOCTL 失败", L"IOCTL falhou", L"Сбой IOCTL" } },
        { L"adapter has no IP configuration", { L"l'adaptateur n'a pas de configuration IP", L"适配器没有 IP 配置", L"o adaptador não tem configuração de IP", L"у адаптера нет настроек IP" } },
        { L"adapter has no IPv4 entry",       { L"l'adaptateur n'a pas d'entrée IPv4", L"适配器没有 IPv4 条目", L"o adaptador não tem entrada IPv4", L"у адаптера нет записи IPv4" } },
        { L"adapter not listed (disconnected?)", { L"adaptateur absent de la liste (déconnecté ?)", L"未列出该适配器（已断开？）", L"adaptador não listado (desconectado?)", L"адаптер не найден (отключен?)" } },
        { L"adapter not listed", { L"adaptateur absent de la liste", L"未列出该适配器", L"adaptador não listado", L"адаптер не найден" } },
        { L"affinity change refused", { L"changement d'affinité refusé", L"亲和性更改被拒绝", L"alteração de afinidade recusada", L"смена привязки к ядрам отклонена" } },
        { L"call failed",        { L"échec de l'appel", L"调用失败", L"a chamada falhou", L"сбой вызова" } },
        { L"cannot open the physical drive", { L"impossible d'ouvrir le disque physique", L"无法打开物理驱动器", L"não foi possível abrir a unidade física", L"не удалось открыть физический диск" } },
        { L"descriptor has no serial",       { L"le descripteur n'a pas de numéro de série", L"描述符中没有序列号", L"o descritor não tem número de série", L"в дескрипторе нет серийного номера" } },
        { L"device not reachable",           { L"périphérique inaccessible", L"无法访问设备", L"dispositivo inacessível", L"устройство недоступно" } },
        { L"disk not listed",    { L"disque absent de la liste", L"未列出该磁盘", L"disco não listado", L"диск не найден" } },
        { L"drive not listed",   { L"lecteur absent de la liste", L"未列出该驱动器", L"unidade não listada", L"диск не найден" } },
        { L"field empty",        { L"champ vide", L"字段为空", L"campo vazio", L"поле пустое" } },
        { L"firmware table unavailable", { L"table du firmware indisponible", L"固件表不可用", L"tabela de firmware indisponível", L"таблица микропрограммы недоступна" } },
        { L"interface not listed",       { L"interface absente de la liste", L"未列出该接口", L"interface não listada", L"интерфейс не найден" } },
        { L"key not found",      { L"clé introuvable", L"未找到键", L"chave não encontrada", L"ключ не найден" } },
        { L"needs write access to the device", { L"nécessite un accès en écriture au périphérique", L"需要对设备的写入权限", L"requer acesso de gravação ao dispositivo", L"требуется доступ на запись к устройству" } },
        { L"no ASCII identifiers", { L"aucun identifiant ASCII", L"没有 ASCII 标识符", L"sem identificadores ASCII", L"нет ASCII-идентификаторов" } },
        { L"no output",          { L"aucune sortie", L"无输出", L"sem saída", L"нет вывода" } },
        { L"no override set",    { L"aucun remplacement défini", L"未设置覆盖", L"nenhuma substituição definida", L"переопределение не задано" } },
        { L"no populated socket",{ L"aucun socket occupé", L"没有已安装的插槽", L"nenhum soquete ocupado", L"нет занятых сокетов" } },
        { L"no value returned",  { L"aucune valeur renvoyée", L"未返回任何值", L"nenhum valor retornado", L"значение не возвращено" } },
        { L"not NTFS or no access", { L"pas NTFS ou accès refusé", L"不是 NTFS 或无权访问", L"não é NTFS ou sem acesso", L"не NTFS или нет доступа" } },
        { L"not read",           { L"non lu", L"未读取", L"não lido", L"не прочитано" } },
        { L"not supported by this device", { L"non pris en charge par ce périphérique", L"此设备不支持", L"não suportado por este dispositivo", L"не поддерживается этим устройством" } },
        { L"raw table unavailable", { L"table brute indisponible", L"原始表不可用", L"tabela bruta indisponível", L"необработанная таблица недоступна" } },
        { L"unsupported file system or no access", { L"système de fichiers non pris en charge ou accès refusé", L"不支持的文件系统或无权访问", L"sistema de arquivos não suportado ou sem acesso", L"файловая система не поддерживается или нет доступа" } },
        { L"volume not listed",  { L"volume absent de la liste", L"未列出该卷", L"volume não listado", L"том не найден" } },
        { L"unknown",            { L"inconnu", L"未知", L"desconhecido", L"неизвестно" } },

        // ---- verdict and analysis
        { L"NO SIGNS OF SPOOFING",          { L"AUCUN SIGNE D'USURPATION", L"未发现欺骗迹象", L"SEM SINAIS DE SPOOFING", L"ПРИЗНАКОВ ПОДМЕНЫ НЕТ" } },
        { L"DETECTABLE  •  {}",             { L"DÉTECTABLE  •  {0}", L"可被检测到  •  {0}", L"DETECTÁVEL  •  {0}", L"ОБНАРУЖИМО  •  {0}" } },
        { L"SPOOFING LIKELY  •  {}",        { L"USURPATION PROBABLE  •  {0}", L"很可能存在欺骗  •  {0}", L"SPOOFING PROVÁVEL  •  {0}", L"ВЕРОЯТНА ПОДМЕНА  •  {0}" } },
        { L"LIMITED, DRIVER NOT LOADED  •  {}", { L"LIMITÉ, PILOTE NON CHARGÉ  •  {0}", L"受限，驱动未加载  •  {0}", L"LIMITADO, DRIVER NÃO CARREGADO  •  {0}", L"ОГРАНИЧЕНО, ДРАЙВЕР НЕ ЗАГРУЖЕН  •  {0}" } },
        { L"LIMITED, DRIVER NOT LOADED",    { L"LIMITÉ, PILOTE NON CHARGÉ", L"受限，驱动未加载", L"LIMITADO, DRIVER NÃO CARREGADO", L"ОГРАНИЧЕНО, ДРАЙВЕР НЕ ЗАГРУЖЕН" } },
        { L"HIGH",    { L"ÉLEVÉ", L"高", L"ALTO", L"ВЫСОКИЙ" } },
        { L"WARNING", { L"AVERTISSEMENT", L"警告", L"AVISO", L"ПРЕДУПРЕЖДЕНИЕ" } },
        { L"NOTE",    { L"NOTE", L"备注", L"NOTA", L"ЗАМЕТКА" } },
        { L"[HIGH] ", { L"[ÉLEVÉ] ", L"[高] ", L"[ALTO] ", L"[ВЫСОКИЙ] " } },
        { L"[WARN] ", { L"[AVERT.] ", L"[警告] ", L"[AVISO] ", L"[ПРЕДУПР.] " } },
        { L"[note] ", { L"[note] ", L"[备注] ", L"[nota] ", L"[заметка] " } },
        { L"SEVERITY", { L"GRAVITÉ", L"严重程度", L"GRAVIDADE", L"ВАЖНОСТЬ" } },
        { L"ITEM",     { L"ÉLÉMENT", L"项目", L"ITEM", L"ЭЛЕМЕНТ" } },
        { L"FINDING",  { L"CONSTAT", L"发现", L"ACHADO", L"РЕЗУЛЬТАТ" } },
        { L"System",   { L"Système", L"系统", L"Sistema", L"Система" } },
        { L"Spoofing analysis", { L"Analyse d'usurpation", L"欺骗分析", L"Análise de spoofing", L"Анализ подмены" } },
        { L"CLOSE",  { L"FERMER", L"关闭", L"FECHAR", L"ЗАКРЫТЬ" } },
        { L"COPY",   { L"COPIER", L"复制", L"COPIAR", L"КОПИРОВАТЬ" } },
        { L"COPIED", { L"COPIÉ", L"已复制", L"COPIADO", L"СКОПИРОВАНО" } },
        { L"YES",    { L"OUI", L"是", L"SIM", L"ДА" } },
        { L"NO",     { L"NON", L"否", L"NÃO", L"НЕТ" } },
        { L"{} high", { L"{0} élevé(s)", L"{0} 个高危", L"{0} alto(s)", L"высоких: {0}" } },
        { L"{} warning",  { L"{0} avertissement", L"{0} 个警告", L"{0} aviso", L"предупреждений: {0}" } },
        { L"{} warnings", { L"{0} avertissements", L"{0} 个警告", L"{0} avisos", L"предупреждений: {0}" } },
        { L"{} note",  { L"{0} note", L"{0} 条备注", L"{0} nota", L"заметок: {0}" } },
        { L"{} notes", { L"{0} notes", L"{0} 条备注", L"{0} notas", L"заметок: {0}" } },
        { L"Nothing flagged. This only covers what the tool can see: a spoofer that rewrites a value consistently at every level is invisible to it, which is what the saved baseline is for.",
          { L"Rien de signalé. Cela ne couvre que ce que l'outil peut voir : un spoofer qui réécrit une valeur de façon cohérente à tous les niveaux lui est invisible, c'est à cela que sert la référence enregistrée.",
            L"未发现可疑项。这只涵盖本工具能看到的内容：如果欺骗程序在每个层级都一致地改写了某个值，本工具将无法发现，这正是保存基准的用途。",
            L"Nada sinalizado. Isso cobre apenas o que a ferramenta consegue ver: um spoofer que reescreve um valor de forma consistente em todos os níveis é invisível para ela, e é para isso que serve a base salva.",
            L"Ничего не обнаружено. Проверка охватывает только то, что видит программа: подмена, согласованно меняющая значение на всех уровнях, ей не видна — именно для этого нужен сохраненный эталон." } },
        { L"({} more not shown)", { L"({0} de plus non affichés)", L"（另有 {0} 项未显示）", L"(mais {0} não exibidos)", L"(еще {0} не показано)" } },

        // ---- findings
        { L"the kernel driver could not read this value", { L"le pilote noyau n'a pas pu lire cette valeur", L"内核驱动无法读取此值", L"o driver de kernel não conseguiu ler este valor", L"драйвер ядра не смог прочитать это значение" } },
        { L"placeholder text, not a real serial (common on cheap boards, but also what spoofers write)",
          { L"texte par défaut, pas un vrai numéro de série (fréquent sur les cartes bas de gamme, mais c'est aussi ce qu'écrivent les spoofers)",
            L"占位文本，不是真实序列号（廉价主板上很常见，但欺骗程序也会写入这种值）",
            L"texto de preenchimento, não é um serial real (comum em placas baratas, mas também é o que spoofers gravam)",
            L"текст-заглушка, а не настоящий серийный номер (часто встречается на дешевых платах, но так же пишут и программы подмены)" } },
        { L"value is one repeated character (all zero / all F / ...)", { L"la valeur est un seul caractère répété (que des zéros / que des F / ...)", L"该值由同一个字符重复构成（全 0 / 全 F / ...）", L"o valor é um único caractere repetido (tudo zero / tudo F / ...)", L"значение состоит из одного повторяющегося символа (все нули / все F / ...)" } },
        { L"not a well-formed GUID", { L"GUID mal formé", L"不是格式正确的 GUID", L"não é um GUID bem formado", L"некорректный GUID" } },
        { L"not a random (version 4) GUID, but Windows generates MachineGuid that way", { L"pas un GUID aléatoire (version 4), alors que Windows génère MachineGuid ainsi", L"不是随机（版本 4）GUID，而 Windows 生成 MachineGuid 时使用的正是这种格式", L"não é um GUID aleatório (versão 4), mas o Windows gera o MachineGuid assim", L"не случайный GUID (версия 4), хотя Windows создает MachineGuid именно таким" } },
        { L"does not have the 5-5-5-5 Product ID layout", { L"n'a pas le format 5-5-5-5 d'un ID de produit", L"不符合 5-5-5-5 的产品 ID 格式", L"não tem o formato 5-5-5-5 de ID do produto", L"не соответствует формату Product ID 5-5-5-5" } },
        { L"malformed MAC address", { L"adresse MAC mal formée", L"MAC 地址格式错误", L"endereço MAC malformado", L"некорректный MAC-адрес" } },
        { L"multicast bit set: not a valid adapter address", { L"bit multicast activé : adresse d'adaptateur invalide", L"已设置多播位：不是有效的适配器地址", L"bit de multicast ativado: não é um endereço de adaptador válido", L"установлен бит multicast: недопустимый адрес адаптера" } },
        { L"locally administered address (randomised). Real adapters ship with a universal one; MAC changers produce this. Windows' \"random hardware addresses\" Wi-Fi option does too",
          { L"adresse administrée localement (aléatoire). Les vrais adaptateurs sont livrés avec une adresse universelle ; les outils de changement de MAC en produisent une comme celle-ci, tout comme l'option Wi-Fi « adresses matérielles aléatoires » de Windows",
            L"本地管理地址（随机）。真实网卡出厂时使用全局唯一地址；MAC 修改工具会产生这种地址，Windows 的 Wi-Fi“随机硬件地址”选项也会如此",
            L"endereço administrado localmente (aleatório). Adaptadores reais saem de fábrica com um endereço universal; alteradores de MAC produzem isto, e a opção \"endereços de hardware aleatórios\" do Wi-Fi do Windows também",
            L"локально администрируемый адрес (случайный). Настоящие адаптеры поставляются с универсальным адресом; такие адреса создают программы смены MAC, а также параметр Wi-Fi «случайные аппаратные адреса» в Windows" } },
        { L"disk serial is implausibly short", { L"le numéro de série du disque est invraisemblablement court", L"磁盘序列号短得不合常理", L"o serial do disco é implausivelmente curto", L"серийный номер диска неправдоподобно короткий" } },
        { L"{} of {} routes disagree with the kernel value: {}",
          { L"{0} voies sur {1} diffèrent de la valeur du noyau : {2}", L"{1} 种途径中有 {0} 种与内核值不一致：{2}", L"{0} de {1} rotas divergem do valor do kernel: {2}", L"{0} из {1} способов расходятся со значением ядра: {2}" } },
        { L"{} of {} routes disagree with the kernel value for {}: {}",
          { L"{0} voies sur {1} diffèrent de la valeur du noyau pour {2} : {3}", L"{1} 种途径中有 {0} 种与内核值（{2}）不一致：{3}", L"{0} de {1} rotas divergem do valor do kernel para {2}: {3}", L"{0} из {1} способов расходятся со значением ядра для {2}: {3}" } },
        { L"current MAC {} differs from the permanent MAC {}: the address has been changed",
          { L"la MAC actuelle {0} diffère de la MAC permanente {1} : l'adresse a été modifiée", L"当前 MAC {0} 与永久 MAC {1} 不同：该地址已被修改", L"o MAC atual {0} difere do MAC permanente {1}: o endereço foi alterado", L"текущий MAC {0} отличается от постоянного MAC {1}: адрес был изменен" } },
        { L"the Cryptography registry key was last written {}, {} days after Windows was installed ({}). MachineGuid is normally written once, at install (an in-place Windows upgrade can also do this)",
          { L"la clé de registre Cryptography a été modifiée pour la dernière fois le {0}, {1} jours après l'installation de Windows ({2}). MachineGuid n'est normalement écrit qu'une fois, à l'installation (une mise à niveau sur place de Windows peut aussi le faire)",
            L"Cryptography 注册表项最后写入于 {0}，距 Windows 安装（{2}）已过 {1} 天。MachineGuid 通常只在安装时写入一次（就地升级 Windows 也可能导致这种情况）",
            L"a chave de registro Cryptography foi gravada pela última vez em {0}, {1} dias após a instalação do Windows ({2}). O MachineGuid normalmente é gravado uma vez, na instalação (uma atualização do Windows no local também pode fazer isso)",
            L"раздел реестра Cryptography последний раз изменялся {0}, через {1} дн. после установки Windows ({2}). MachineGuid обычно записывается один раз при установке (обновление Windows на месте тоже может это сделать)" } },
        { L"test signing is on: unsigned drivers can load, which is how most spoofers get into the kernel",
          { L"le mode test est activé : les pilotes non signés peuvent se charger, c'est ainsi que la plupart des spoofers entrent dans le noyau", L"已开启测试签名：未签名驱动可以加载，大多数欺骗程序正是这样进入内核的", L"a assinatura de teste está ativada: drivers não assinados podem carregar, e é assim que a maioria dos spoofers entra no kernel", L"включен тестовый режим подписи: можно загружать неподписанные драйверы — так большинство программ подмены попадает в ядро" } },
        { L"a hypervisor is present (virtual machine, or a hypervisor-based spoofer / Hyper-V)",
          { L"un hyperviseur est présent (machine virtuelle, ou spoofer basé sur un hyperviseur / Hyper-V)", L"检测到虚拟机监控程序（虚拟机，或基于 Hypervisor 的欺骗程序 / Hyper-V）", L"há um hipervisor presente (máquina virtual, ou spoofer baseado em hipervisor / Hyper-V)", L"обнаружен гипервизор (виртуальная машина, подмена на основе гипервизора или Hyper-V)" } },
        { L"the Security event log was cleared on {} (event 1102)", { L"le journal d'événements Sécurité a été effacé le {0} (événement 1102)", L"安全事件日志已于 {0} 被清除（事件 1102）", L"o log de eventos de Segurança foi limpo em {0} (evento 1102)", L"журнал событий безопасности был очищен {0} (событие 1102)" } },
        { L"an event log was cleared on {} (System event 104)", { L"un journal d'événements a été effacé le {0} (événement Système 104)", L"事件日志已于 {0} 被清除（系统事件 104）", L"um log de eventos foi limpo em {0} (evento 104 do Sistema)", L"журнал событий был очищен {0} (системное событие 104)" } },
        { L"the oldest System log entry is only a few days old on a Windows install that is {} days old (logs are wiped, or are set to a tiny size)",
          { L"l'entrée la plus ancienne du journal Système n'a que quelques jours alors que Windows est installé depuis {0} jours (journaux effacés ou taille minuscule)", L"系统日志中最早的记录只有几天，而 Windows 已安装 {0} 天（日志被清空，或被设置得极小）", L"a entrada mais antiga do log do Sistema tem apenas alguns dias em um Windows instalado há {0} dias (logs apagados ou com tamanho minúsculo)", L"самая старая запись системного журнала имеет возраст всего несколько дней, хотя Windows установлена {0} дн. назад (журналы очищены или имеют крошечный размер)" } },
        { L"the C: USN change journal was created {}, after Windows was installed ({}): it was deleted and recreated, which wipes the file-activity history",
          { L"le journal USN de C: a été créé le {0}, après l'installation de Windows ({1}) : il a été supprimé puis recréé, ce qui efface l'historique d'activité des fichiers", L"C: 盘的 USN 更改日志创建于 {0}，晚于 Windows 安装时间（{1}）：它被删除并重建，从而清除了文件活动历史", L"o diário USN de C: foi criado em {0}, após a instalação do Windows ({1}): ele foi excluído e recriado, o que apaga o histórico de atividade de arquivos", L"журнал изменений USN диска C: создан {0}, уже после установки Windows ({1}): он был удален и создан заново, что стирает историю файловой активности" } },
        { L"Prefetch is enabled but the Prefetch folder is empty on a system that has been in use for {} days: it was cleaned",
          { L"Prefetch est activé mais le dossier Prefetch est vide sur un système utilisé depuis {0} jours : il a été nettoyé", L"已启用 Prefetch，但在已使用 {0} 天的系统上 Prefetch 文件夹为空：它被清理过", L"o Prefetch está ativado, mas a pasta Prefetch está vazia em um sistema em uso há {0} dias: ela foi limpa", L"Prefetch включен, но папка Prefetch пуста в системе, которой пользуются {0} дн.: ее очистили" } },
        { L"{} machine-ID registry keys (Cryptography, SQMClient, hardware profile, Windows Update) were all rewritten around {}, long after Windows was installed: the IDs were regenerated together",
          { L"{0} clés de registre d'identifiant machine (Cryptography, SQMClient, profil matériel, Windows Update) ont toutes été réécrites vers le {1}, bien après l'installation de Windows : les identifiants ont été régénérés ensemble", L"{0} 个机器 ID 注册表项（Cryptography、SQMClient、硬件配置文件、Windows Update）都在 {1} 前后被重写，远晚于 Windows 安装时间：这些 ID 被一起重新生成", L"{0} chaves de registro de ID da máquina (Cryptography, SQMClient, perfil de hardware, Windows Update) foram todas reescritas por volta de {1}, muito depois da instalação do Windows: os IDs foram regenerados juntos", L"{0} разделов реестра с ID компьютера (Cryptography, SQMClient, профиль оборудования, Windows Update) были перезаписаны примерно {1}, спустя долгое время после установки Windows: идентификаторы создали заново все сразу" } },
        { L"the SMBIOS table is structurally broken (a record has an impossible length or the table has no end marker): it was edited without keeping the format intact",
          { L"la table SMBIOS est structurellement corrompue (un enregistrement a une longueur impossible ou la table n'a pas de marqueur de fin) : elle a été modifiée sans respecter le format", L"SMBIOS 表结构已损坏（某条记录长度不可能成立，或表没有结束标记）：它被编辑过，且没有保持格式完整", L"a tabela SMBIOS está estruturalmente corrompida (um registro tem comprimento impossível ou a tabela não tem marcador de fim): ela foi editada sem manter o formato", L"таблица SMBIOS структурно повреждена (у записи невозможная длина или нет маркера конца): ее изменили, не сохранив формат" } },
        { L"the SMBIOS table has two records with the same handle: a copied or patched record",
          { L"la table SMBIOS contient deux enregistrements avec le même handle : un enregistrement copié ou modifié", L"SMBIOS 表中有两条记录句柄相同：存在被复制或修补的记录", L"a tabela SMBIOS tem dois registros com o mesmo handle: um registro copiado ou modificado", L"в таблице SMBIOS две записи с одинаковым дескриптором: запись скопирована или исправлена" } },
        { L"the SMBIOS table read through GetSystemFirmwareTable differs from the one WMI returns (first difference at byte {}, in a {} record): one of the two routes is being filtered or rewritten",
          { L"la table SMBIOS lue via GetSystemFirmwareTable diffère de celle renvoyée par WMI (première différence à l'octet {0}, dans un enregistrement {1}) : l'une des deux voies est filtrée ou réécrite", L"通过 GetSystemFirmwareTable 读取的 SMBIOS 表与 WMI 返回的不同（第一处差异在字节 {0}，位于 {1} 记录中）：两条途径之一正在被过滤或改写", L"a tabela SMBIOS lida por GetSystemFirmwareTable difere da retornada pelo WMI (primeira diferença no byte {0}, em um registro {1}): uma das duas rotas está sendo filtrada ou reescrita", L"таблица SMBIOS, прочитанная через GetSystemFirmwareTable, отличается от возвращаемой WMI (первое отличие в байте {0}, в записи {1}): один из двух способов фильтруется или переписывается" } },
        { L"the SMBIOS table read through GetSystemFirmwareTable has a different length than the one WMI returns: one of the two routes is being filtered or rewritten",
          { L"la table SMBIOS lue via GetSystemFirmwareTable a une longueur différente de celle renvoyée par WMI : l'une des deux voies est filtrée ou réécrite", L"通过 GetSystemFirmwareTable 读取的 SMBIOS 表与 WMI 返回的长度不同：两条途径之一正在被过滤或改写", L"a tabela SMBIOS lida por GetSystemFirmwareTable tem tamanho diferente da retornada pelo WMI: uma das duas rotas está sendo filtrada ou reescrita", L"таблица SMBIOS, прочитанная через GetSystemFirmwareTable, имеет другую длину, чем возвращаемая WMI: один из двух способов фильтруется или переписывается" } },
        { L"{} monitor EDID block(s) ({}) have an invalid header or checksum: the serial inside was edited without fixing the checksum",
          { L"{0} bloc(s) EDID de moniteur ({1}) ont un en-tête ou une somme de contrôle invalide : le numéro de série a été modifié sans corriger la somme de contrôle", L"{0} 个显示器 EDID 块（{1}）的头部或校验和无效：其中的序列号被修改但未修正校验和", L"{0} bloco(s) EDID de monitor ({1}) têm cabeçalho ou checksum inválido: o serial interno foi editado sem corrigir o checksum", L"у {0} блок(ов) EDID монитора ({1}) неверный заголовок или контрольная сумма: серийный номер изменили, не исправив контрольную сумму" } },
        { L"{} has its image in {}, which belongs to no loaded module: a manually mapped driver that registered a driver object",
          { L"{0} a son image dans {1}, qui n'appartient à aucun module chargé : un pilote mappé manuellement qui a enregistré un objet pilote", L"{0} 的映像位于 {1}，它不属于任何已加载模块：这是手动映射的驱动，并注册了驱动对象", L"{0} tem sua imagem em {1}, que não pertence a nenhum módulo carregado: um driver mapeado manualmente que registrou um objeto de driver", L"образ {0} находится в {1}, который не принадлежит ни одному загруженному модулю: вручную отображенный драйвер, зарегистрировавший объект драйвера" } },
        { L"{} points into memory that belongs to no loaded driver ({}): a hook set up by a mapped / hidden driver",
          { L"{0} pointe vers une mémoire n'appartenant à aucun pilote chargé ({1}) : un hook installé par un pilote mappé / caché", L"{0} 指向不属于任何已加载驱动的内存（{1}）：这是由映射 / 隐藏驱动设置的钩子", L"{0} aponta para memória que não pertence a nenhum driver carregado ({1}): um hook criado por um driver mapeado / oculto", L"{0} указывает на память, не принадлежащую ни одному загруженному драйверу ({1}): хук, установленный отображенным / скрытым драйвером" } },
        { L"{} is redirected {} (not this driver's own code or its port driver)",
          { L"{0} est redirigé {1} (ce n'est ni le code de ce pilote ni celui de son pilote de port)", L"{0} 被重定向 {1}（不是此驱动自身的代码或其端口驱动）", L"{0} está redirecionado {1} (não é código deste driver nem do seu driver de porta)", L"{0} перенаправлен {1} (это не код самого драйвера и не его порт-драйвера)" } },
        { L"{} is loaded: a driver commonly abused to load unsigned code (it is also shipped with some hardware utilities)",
          { L"{0} est chargé : un pilote couramment détourné pour charger du code non signé (il est aussi fourni avec certains utilitaires matériels)", L"{0} 已加载：这是常被滥用来加载未签名代码的驱动（部分硬件工具也会自带它）", L"{0} está carregado: um driver comumente abusado para carregar código não assinado (também acompanha alguns utilitários de hardware)", L"{0} загружен: драйвер, которым часто злоупотребляют для загрузки неподписанного кода (он также поставляется с некоторыми утилитами для оборудования)" } },
        { L"driver integrity checks did not run (rebuild and reload HWIDDriver.sys)", { L"les contrôles d'intégrité du pilote n'ont pas été exécutés (recompilez et rechargez HWIDDriver.sys)", L"驱动完整性检查未运行（请重新编译并重新加载 HWIDDriver.sys）", L"as verificações de integridade do driver não foram executadas (recompile e recarregue o HWIDDriver.sys)", L"проверки целостности драйвера не выполнялись (пересоберите и перезагрузите HWIDDriver.sys)" } },
        { L"the kernel driver returned a different {} on a second read ({} then {}): a value that changes between reads is being generated",
          { L"le pilote noyau a renvoyé un {0} différent à la seconde lecture ({1} puis {2}) : une valeur qui change entre deux lectures est générée", L"内核驱动第二次读取时返回了不同的 {0}（先 {1}，后 {2}）：在两次读取之间发生变化的值是被生成出来的", L"o driver de kernel retornou um {0} diferente na segunda leitura ({1} depois {2}): um valor que muda entre leituras está sendo gerado", L"драйвер ядра вернул другое значение {0} при втором чтении ({1}, затем {2}): значение, меняющееся между чтениями, генерируется" } },
        { L"first run: the current values were saved as the baseline ({})", { L"premier lancement : les valeurs actuelles ont été enregistrées comme référence ({0})", L"首次运行：当前值已保存为基准（{0}）", L"primeira execução: os valores atuais foram salvos como base ({0})", L"первый запуск: текущие значения сохранены как эталон ({0})" } },
        { L"differs from the baseline saved {} (was {})", { L"diffère de la référence enregistrée le {0} (était {1})", L"与 {0} 保存的基准不同（原为 {1}）", L"difere da base salva em {0} (era {1})", L"отличается от эталона, сохраненного {0} (было {1})" } },
        { L"another disk reports the same serial number ({}); physical disks are unique", { L"un autre disque signale le même numéro de série ({0}) ; les disques physiques sont uniques", L"另一块磁盘报告了相同的序列号（{0}）；物理磁盘的序列号应当唯一", L"outro disco informa o mesmo número de série ({0}); discos físicos são únicos", L"другой диск сообщает тот же серийный номер ({0}); у физических дисков номера уникальны" } },
        { L"the kernel driver is not loaded: every value comes from user mode, which a kernel-level spoofer controls",
          { L"le pilote noyau n'est pas chargé : toutes les valeurs viennent du mode utilisateur, que contrôle un spoofer au niveau noyau", L"内核驱动未加载：所有值都来自用户模式，而内核级欺骗程序可以控制用户模式", L"o driver de kernel não está carregado: todos os valores vêm do modo de usuário, que um spoofer em nível de kernel controla", L"драйвер ядра не загружен: все значения получены в пользовательском режиме, который контролирует подмена на уровне ядра" } },

        // ---- log
        { L"Kernel driver unavailable, showing user-mode values: {}", { L"Pilote noyau indisponible, affichage des valeurs du mode utilisateur : {0}", L"内核驱动不可用，显示用户模式的值：{0}", L"Driver de kernel indisponível, exibindo valores do modo de usuário: {0}", L"Драйвер ядра недоступен, показаны значения пользовательского режима: {0}" } },
        { L"no data", { L"aucune donnée", L"无数据", L"sem dados", L"нет данных" } },
        { L"Kernel driver read {} values: {}, {}, {}", { L"Le pilote noyau a lu {0} valeurs : {1}, {2}, {3}", L"内核驱动读取了 {0} 个值：{1}、{2}、{3}", L"O driver de kernel leu {0} valores: {1}, {2}, {3}", L"Драйвер ядра прочитал значений: {0}: {1}, {2}, {3}" } },
        { L"Read {} values: {}, {}, {}", { L"{0} valeurs lues : {1}, {2}, {3}", L"已读取 {0} 个值：{1}、{2}、{3}", L"{0} valores lidos: {1}, {2}, {3}", L"Прочитано значений: {0}: {1}, {2}, {3}" } },
        { L"{} volume",  { L"{0} volume", L"{0} 个卷", L"{0} volume", L"томов: {0}" } },
        { L"{} volumes", { L"{0} volumes", L"{0} 个卷", L"{0} volumes", L"томов: {0}" } },
        { L"{} network adapter",  { L"{0} carte réseau", L"{0} 个网络适配器", L"{0} adaptador de rede", L"сетевых адаптеров: {0}" } },
        { L"{} network adapters", { L"{0} cartes réseau", L"{0} 个网络适配器", L"{0} adaptadores de rede", L"сетевых адаптеров: {0}" } },
        { L"{} disk",  { L"{0} disque", L"{0} 个磁盘", L"{0} disco", L"дисков: {0}" } },
        { L"{} disks", { L"{0} disques", L"{0} 个磁盘", L"{0} discos", L"дисков: {0}" } },
        { L"Analysis: {}  (click the verdict for details)", { L"Analyse : {0}  (cliquez sur le verdict pour les détails)", L"分析：{0}（点击结论查看详情）", L"Análise: {0}  (clique no veredito para detalhes)", L"Анализ: {0}  (нажмите на вывод для подробностей)" } },
    };

    // ---- matcher
    struct Template
    {
        std::vector<std::wstring> lits;   // literal pieces around the {} holes (lits.size() == holes + 1)
        const Entry* entry;
    };

    struct Index
    {
        std::unordered_map<std::wstring, const Entry*> exact;
        std::vector<Template> templates;

        Index()
        {
            for (const Entry& e : kEntries)
            {
                const std::wstring en = e.en;
                if (en.find(L"{}") == std::wstring::npos)
                {
                    exact[en] = &e;
                    continue;
                }
                Template t;
                t.entry = &e;
                size_t pos = 0;
                for (;;)
                {
                    const size_t hole = en.find(L"{}", pos);
                    if (hole == std::wstring::npos)
                    {
                        t.lits.push_back(en.substr(pos));
                        break;
                    }
                    t.lits.push_back(en.substr(pos, hole - pos));
                    pos = hole + 2;
                }
                templates.push_back(std::move(t));
            }
        }
    };

    const Index& GetIndex()
    {
        static const Index idx;
        return idx;
    }

    bool Match(const std::wstring& s, const Template& t, std::vector<std::wstring>& caps)
    {
        const std::wstring& first = t.lits.front();
        const std::wstring& last = t.lits.back();
        if (s.size() < first.size() + last.size() || s.compare(0, first.size(), first) != 0 ||
            s.compare(s.size() - last.size(), last.size(), last) != 0)
            return false;

        // "{} volume", "{} FLAG", ... are count phrases: only a number may stand in the hole.
        if (first.empty() && t.lits.size() == 2 && last.find(L'(') == std::wstring::npos)
        {
            const size_t n = s.size() - last.size();
            if (n == 0 || s.find_first_not_of(L"0123456789", 0) < n)
                return false;
        }

        caps.clear();
        size_t pos = first.size();
        const size_t end = s.size() - last.size();
        for (size_t i = 1; i + 1 < t.lits.size(); ++i)
        {
            const size_t at = s.find(t.lits[i], pos);
            if (at == std::wstring::npos || at + t.lits[i].size() > end)
                return false;
            caps.push_back(s.substr(pos, at - pos));
            pos = at + t.lits[i].size();
        }
        if (pos > end)
            return false;
        caps.push_back(s.substr(pos, end - pos));
        return true;
    }

    std::wstring TranslateText(const std::wstring& s, int column, int depth);

    std::wstring Fill(const wchar_t* tpl, const std::vector<std::wstring>& caps, int column, int depth)
    {
        std::wstring out;
        for (const wchar_t* p = tpl; *p; ++p)
        {
            if (p[0] == L'{' && p[1] >= L'0' && p[1] <= L'9' && p[2] == L'}')
            {
                const size_t n = static_cast<size_t>(p[1] - L'0');
                if (n < caps.size())
                    out += TranslateText(caps[n], column, depth + 1);   // values stay as they are, phrases are translated
                p += 2;
            }
            else
                out += *p;
        }
        return out;
    }

    std::wstring TranslateText(const std::wstring& s, int column, int depth)
    {
        if (s.empty() || depth > 3)
            return s;
        const Index& idx = GetIndex();

        auto it = idx.exact.find(s);
        if (it != idx.exact.end())
            return it->second->t[column];

        std::vector<std::wstring> caps;
        for (const Template& t : idx.templates)
            if (Match(s, t, caps))
                return Fill(t.entry->t[column], caps, column, depth);

        // "Kernel driver  •  method" and similar: translate each part on its own.
        static const std::wstring sep = L"  •  ";
        if (s.find(sep) != std::wstring::npos)
        {
            std::wstring out;
            size_t pos = 0;
            for (;;)
            {
                const size_t at = s.find(sep, pos);
                const std::wstring part = s.substr(pos, at == std::wstring::npos ? std::wstring::npos : at - pos);
                out += TranslateText(part, column, depth + 1);
                if (at == std::wstring::npos)
                    break;
                out += sep;
                pos = at + sep.size();
            }
            return out;
        }
        return s;
    }
}

namespace Lang
{
    CString Tr(const CString& s)
    {
        const Language l = Current();
        if (l == Language::English || s.IsEmpty())
            return s;
        const int column = static_cast<int>(l) - 1;   // fr, zh, pt, ru
        const std::wstring out = TranslateText(std::wstring(s.GetString(), s.GetLength()), column, 0);
        return CString(out.c_str(), static_cast<int>(out.size()));
    }
}
