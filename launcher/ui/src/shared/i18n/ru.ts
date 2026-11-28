import type { InstallPackage } from "../api/protocol.ts";

export interface Dictionary {
	loading: string;
	nickname: string;
	nicknameHint: string;
	continue: string;
	save: string;
	noGame: string;
	installPath: string;
	installHint: string;
	noInstallPath: string;
	installStages: Record<"manifest" | "checking" | "restoring", string>;
	launchStages: Record<"starting" | "injecting" | "in_game", string>;
	installPackages: Record<InstallPackage, string>;
	launcherUpdate: { check: string; download: string };
	verifyFiles: string;
	filesVerified: string;
	chooseGame: string;
	play: string;
	news: string;
	newsUnavailable: string;
	mediaPost: string;
	openPost: string;
	guide: string;
	serverList: string;
	refreshServers: string;
	serversUnavailable: string;
	staleServers: string;
	serverLocked: string;
	ping: string;
	milliseconds: string;
	gameHint: string;
	updates: string;
	general: string;
	newsSubtitle: string;
	newsSearch: string;
	newsEmpty: string;
	soonTitle: string;
	soonText: string;
	nav: Record<"play" | "news" | "mods" | "settings", string>;
	window: { minimize: string; close: string };
	errors: Record<string, string>;
}

export const ru: Dictionary = {
	loading: "Загрузка…",
	nickname: "Игровой никнейм",
	nicknameHint: "От 3 до 24 символов. Латинские буквы, цифры и подчёркивание.",
	continue: "Продолжить",
	save: "Сохранить",
	noGame: "Путь к игре не выбран",
	installPath: "Папка установки игры",
	installHint: "Выберите папку, в которую лаунчер будет скачивать файлы игры.",
	noInstallPath: "Папка установки не выбрана",
	installStages: { manifest: "Получаем список файлов…", checking: "Проверяем файлы…", restoring: "Скачиваем и распаковываем…" },
	launchStages: { starting: "Запускаем игру…", injecting: "Загружаем мультиплеер…", in_game: "В игре" },
	installPackages: { game: "Игра", multiplayer: "Мультиплеер", launcher: "Лаунчер" },
	launcherUpdate: { check: "Проверяем обновление…", download: "Скачиваем обновление…" },
	verifyFiles: "Проверить файлы",
	filesVerified: "Файлы проверены",
	chooseGame: "Выбрать",
	play: "Играть",
	news: "Новости",
	newsUnavailable: "Посты недоступны. Откройте канал в Telegram.",
	mediaPost: "Медиапубликация",
	openPost: "Открыть пост",
	guide: "Как начать",
	serverList: "Сервера",
	refreshServers: "Обновить серверы",
	serversUnavailable: "Список серверов временно недоступен.",
	staleServers: "Онлайн не обновился. Показаны последние данные.",
	serverLocked: "Сервер требует пароль. Для входа используйте официальный клиент Arizona RP.",
	ping: "Задержка до игрового сервера",
	milliseconds: "мс",
	gameHint: "Выберите файл SanAndreas.exe в папке Gameface\\Binaries\\Win64.",
	updates: "Обновления",
	general: "Общие",
	newsSubtitle: "Последние публикации из Telegram",
	newsSearch: "Поиск по новостям",
	newsEmpty: "Ничего не найдено.",
	soonTitle: "Скоро",
	soonText: "Раздел готовится к открытию",
	nav: { play: "Играть", news: "Новости", mods: "Модификации", settings: "Настройки" },
	window: { minimize: "Свернуть", close: "Закрыть" },
	errors: {
		launcher_update_failed: "Обновление лаунчера не установилось. Можно продолжить с текущей версией.",
		bad_nickname: "Недопустимый никнейм.",
		settings_save: "Не удалось сохранить настройки.",
		pick_game: "Не удалось выбрать файл игры.",
		pick_install_folder: "Не удалось выбрать папку установки.",
		install_manifest_missing: "Манифест обновления не найден.",
		install_manifest: "Манифест повреждён или имеет неподдерживаемый формат.",
		install_path_conflict: "Пакеты задают разные файлы для одного пути или пересекаются по пути папки.",
		install_network: "Ошибка подключения к хранилищу игры. Попробуйте ещё раз.",
		install_blob_missing: "В хранилище отсутствует файл из манифеста.",
		install_integrity: "Скачанный файл не прошёл проверку целостности.",
		install_disk: "Ошибка доступа к папке установки. Проверьте права и свободное место.",
		wrong_game: "Выберите SanAndreas.exe из GTA San Andreas — The Definitive Edition.",
		no_server: "Выберите сервер Arizona RP.",
		server_locked: "Для входа на этот сервер используйте официальный клиент Arizona RP.",
		client_missing: "В папке установки игры нет orvex-client-samp.dll. Нажмите «Проверить файлы».",
		no_game: "SanAndreas.exe не найден в папке установки. Нажмите «Проверить файлы».",
		kill_failed: "Не удалось закрыть запущенную игру.",
		inject_failed: "Не удалось загрузить мультиплеер. Подробности в launcher.log.",
		client_unloaded: "Мультиплеер выгрузился. Игра закрыта.",
		game_exited: "Игра закрылась до подключения к серверу.",
		create_process: "Не удалось запустить игру.",
		native_only: "Запуск игры доступен в приложении Windows.",
	},
};
