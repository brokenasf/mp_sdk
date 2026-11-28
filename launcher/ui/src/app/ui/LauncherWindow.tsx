import { useState } from "react";
import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { SoonPage } from "../../pages/soon/ui/SoonPage.tsx";
import { launcher } from "../../shared/api/requests.ts";
import { Logo } from "../../shared/brand/logo.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { Icon } from "../../shared/ui/Icon.tsx";
import { ModalShell } from "../../shared/ui/ModalShell.tsx";
import { Sidebar, type Page } from "../../widgets/sidebar/ui/Sidebar.tsx";
import { TitleBar } from "../../widgets/title-bar/ui/TitleBar.tsx";
import { NicknameInput, validNickname } from "./GameSetup.tsx";
import { TelegramNews } from "./TelegramNews.tsx";

const selectedKey = "orvex.launcher.game";
const field = "w-full min-w-0 border-0 bg-transparent p-0 text-[13px] font-bold text-cream";
const smallButton = "shrink-0 rounded-md bg-raise px-3 py-2 text-xs font-bold enabled:hover:bg-pink disabled:opacity-40";

export function LauncherWindow() {
	const { t } = useLang();
	const { settings, games, loading, launch, runningGames, canPlay, canRefresh, error } = useSettingsStore();
	const [page, setPage] = useState<Page>("play");
	const [settingsOpen, setSettingsOpen] = useState(false);
	const [savedGame, setSavedGame] = useState(() => localStorage.getItem(selectedKey) ?? "");
	const [nicknameInput, setNickname] = useState<string>();
	const [addressInput, setAddress] = useState<string>();
	const [portInput, setPort] = useState<string>();
	const game = games.includes(savedGame) ? savedGame : games[0] ?? "";
	const savedNickname = settings?.nickname ?? "";
	const nickname = nicknameInput ?? savedNickname;
	const address = addressInput ?? settings?.address ?? "127.0.0.1";
	const port = portInput ?? String(settings?.port ?? 27020);
	const busy = !canPlay;
	const executableFor = (name: string) => settings && Object.prototype.hasOwnProperty.call(settings.executables, name)
		? settings.executables[name] : "";
	const selectGame = (name: string) => {
		localStorage.setItem(selectedKey, name);
		setSavedGame(name);
	};
	const pickExecutable = (name: string) => {
		selectGame(name);
		launcher.pickExecutable(name);
	};
	const nicknameControl = { nickname, savedNickname, onChange: setNickname, disabled: busy };

	return (
		<div className="flex h-screen select-none overflow-hidden bg-night font-body text-cream">
			<TitleBar />
			<Sidebar page={page} nickname={savedNickname} onNavigate={(target) => {
				if (target === "settings") setSettingsOpen(true);
				else setPage(target);
			}} />
			{page === "play" ? (
				<main className="flex min-h-0 min-w-0 flex-1 flex-col bg-panel">
					<section className="flex min-h-0 flex-1 flex-col gap-5 overflow-y-auto px-6 py-7">
						<header className="flex h-[68px] shrink-0 items-center gap-4 rounded-md bg-gradient-to-r from-wine-900 via-wine-950 to-panel px-5">
							<Logo variant="mark" className="h-9" />
							<h1 className="flex-1 text-[14px] font-extrabold">{t.games}</h1>
						<button type="button" className={smallButton} disabled={!canRefresh} onClick={launcher.refreshGames}>{t.refresh}</button>
						</header>
						{!games.length && <p role="status" className="text-[13px] text-haze">{loading ? t.loading : t.empty}</p>}
						<div className="grid grid-cols-2 gap-3 min-[960px]:grid-cols-3">
							{games.map((name) => {
								const path = executableFor(name);
								return (
									<article key={name} className={`min-w-0 rounded-lg border bg-row p-3 ${name === game ? "border-pink/60" : "border-line"}`}>
										<button type="button" aria-pressed={name === game} disabled={busy} onClick={() => selectGame(name)}
											className="mb-3 flex w-full items-center gap-2 rounded-md px-1 py-2 text-left text-[13px] font-bold enabled:hover:text-pink">
											<Icon name="play" className={`h-4 w-4 shrink-0 ${name === game ? "text-pink" : "text-haze"}`} />
											<span className="truncate" title={name}>{name}</span>
										</button>
										<div className="flex min-w-0 flex-wrap items-center gap-2">
											<span className="min-w-0 flex-1 truncate text-xs text-haze" title={path}>{path || t.noExecutable}</span>
											<button type="button" className={smallButton} disabled={busy} onClick={() => pickExecutable(name)}
												aria-label={`${t.pickExecutable} · ${name}`}>{t.pickExecutable}</button>
										</div>
									</article>
								);
							})}
						</div>
					</section>
					<footer className="shrink-0 border-t border-line bg-panel px-6 py-4">
						{launch !== "idle" && <p role="status" className="mb-2 text-xs font-semibold text-haze">
							{launch === "in_game" && runningGames === 2 ? t.twoGames : t.launch[launch]}
						</p>}
						<form className="flex items-center gap-3" onSubmit={(event) => {
							event.preventDefault();
							if (game && executableFor(game) && validNickname(nickname) && !busy)
								launcher.play(game, address.trim(), Number(port), nickname);
						}}>
							<NicknameInput {...nicknameControl} />
							<label className="flex h-12 min-w-0 flex-1 flex-col justify-center gap-0.5 rounded-md bg-row px-3">
								<span className="text-[11px] font-semibold text-haze">{t.address}</span>
								<input className={field} disabled={busy} required value={address} onChange={(event) => setAddress(event.target.value)} />
							</label>
							<label className="flex h-12 w-20 shrink-0 flex-col justify-center gap-0.5 rounded-md bg-row px-3">
								<span className="text-[11px] font-semibold text-haze">{t.port}</span>
								<input className={field} type="number" disabled={busy} required min={1} max={65535} value={port}
									onChange={(event) => setPort(event.target.value)} />
							</label>
							<button type="submit" disabled={!game || !executableFor(game) || !validNickname(nickname) || busy}
								className="h-12 w-36 shrink-0 rounded-md bg-raise text-[13px] font-extrabold uppercase enabled:hover:bg-pink disabled:opacity-40">
								{runningGames === 1 && settings?.allowSecondGame ? t.playSecond : t.play}
							</button>
						</form>
					</footer>
				</main>
			) : page === "news" ? (
				<main className="min-h-0 min-w-0 flex-1 overflow-y-auto bg-panel px-8 py-7"><TelegramNews /></main>
			) : <SoonPage title={t.nav[page]} icon={page} />}
			{settingsOpen && <ModalShell head={<h2 id="launcher-settings-title" className="text-[15px] font-bold">{t.nav.settings}</h2>}
				sectionLabel={t.general} onClose={() => setSettingsOpen(false)} labelId="launcher-settings-title" closeLabel={t.window.close}>
				<div className="flex flex-col gap-3">
					<NicknameInput {...nicknameControl} />
					<label className="flex cursor-pointer items-center gap-3 rounded-md bg-row px-3 py-3 text-[13px] font-semibold">
						<input type="checkbox" className="h-4 w-4 shrink-0 accent-pink" checked={settings?.allowSecondGame ?? false}
							disabled={!settings} onChange={(event) => launcher.allowSecondGame(event.target.checked)} />
						{t.allowSecondGame}
					</label>
				</div>
			</ModalShell>}
			{error && (
				<div role="alert" className="fixed bottom-24 right-5 z-40 flex max-w-sm items-center gap-3 rounded-lg border border-line bg-row p-4 text-[13px] text-cream">
					<Icon name="alert" className="h-4 w-4 shrink-0 text-pink" />
					<span>{t.errors[error] ?? t.errors.create_process}</span>
					<button type="button" aria-label={t.window.close} onClick={() => useSettingsStore.setState({ error: null })}>
						<Icon name="close" className="h-4 w-4 text-haze" />
					</button>
				</div>
			)}
		</div>
	);
}
