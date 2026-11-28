import { useEffect, useState } from "react";
import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { PlayButton } from "../../features/play/ui/PlayButton.tsx";
import { InstallProgress } from "../../features/play/ui/InstallProgress.tsx";
import { LaunchProgress } from "../../features/play/ui/LaunchProgress.tsx";
import { launcher } from "../../shared/api/requests.ts";
import type { InstallProgress as InstallState } from "../../shared/api/protocol.ts";
import { SoonPage } from "../../pages/soon/ui/SoonPage.tsx";
import { Logo } from "../../shared/brand/logo.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { Icon } from "../../shared/ui/Icon.tsx";
import { ModalShell } from "../../shared/ui/ModalShell.tsx";
import { Sidebar, type Page } from "../../widgets/sidebar/ui/Sidebar.tsx";
import { TitleBar } from "../../widgets/title-bar/ui/TitleBar.tsx";
import { GameSetup, NicknameInput } from "./GameSetup.tsx";
import { TelegramNews } from "./TelegramNews.tsx";
import { refreshServers, ServerPicker } from "./ServerPicker.tsx";

const gameTitle = "GTA San Andreas — The Definitive Edition";
const selectedServerKey = "orvex.launcher.selectedServer";

export function LauncherWindow({ install }: { install: InstallState }) {
	const { t } = useLang();
	const [page, setPage] = useState<Page>("play");
	const [settingsOpen, setSettingsOpen] = useState(false);
	const [installPromptDismissed, setInstallPromptDismissed] = useState(false);
	const [selectedId, setSelectedId] = useState(() => localStorage.getItem(selectedServerKey) ?? "");
	const settings = useSettingsStore((store) => store.settings);
	const showInstallPrompt = settings !== null && !settings.installPath && !installPromptDismissed && !settingsOpen;
	const error = useSettingsStore((store) => store.error);
	const launch = useSettingsStore((store) => store.launch);
	const installing = install.stage !== "idle" && install.stage !== "verified";
	const launching = launch.stage !== "idle";
	const busy = installing || launching;
	const selectedServer = useSettingsStore((store) => store.servers.find((server) => server.id === selectedId));
	const selectedServerId = selectedServer?.id;
	useEffect(() => {
		if (page !== "play") return;
		const timer = window.setInterval(() => {
			if (document.visibilityState === "visible") refreshServers();
		}, 60_000);
		return () => window.clearInterval(timer);
	}, [page]);
	useEffect(() => {
		if (selectedServerId) launcher.pingServer(selectedServerId);
	}, [selectedServerId]);
	const openSettings = () => setSettingsOpen(true);
	const closeSettings = () => setSettingsOpen(false);

	return (
		<div className="flex h-screen select-none overflow-hidden bg-night font-body text-cream">
			<TitleBar />
			<Sidebar page={page} nickname={settings?.nickname ?? ""} onNavigate={(target) => {
				if (target === "settings") openSettings();
				else setPage(target);
			}} />
			{page === "play" ? (
				<main className="flex min-h-0 min-w-0 flex-1 flex-col bg-panel">
					<section className="flex min-h-0 flex-1 flex-col gap-5 overflow-y-auto px-6 py-7">
						<div className="flex h-[68px] shrink-0 items-center gap-4 rounded-md bg-gradient-to-r from-wine-900 via-wine-950 to-panel px-5">
							<Logo variant="mark" className="h-9" />
							<h1 className="text-[14px] font-extrabold leading-snug">{gameTitle}</h1>
						</div>
						<TelegramNews preview />
					</section>
					<div className="shrink-0 border-t border-line bg-panel px-6 py-4">
						{settings === null ? <p className="text-[13px] text-haze">{t.loading}</p> : (
							<div className="flex items-center gap-3">
								{installing ? <InstallProgress {...install} /> : launching ? <LaunchProgress {...launch} /> : <NicknameInput key={settings.nickname} savedNickname={settings.nickname} />}
								<ServerPicker selectedId={selectedId} onSelect={(id) => {
									localStorage.setItem(selectedServerKey, id);
									setSelectedId(id);
								}} />
								<div className="w-44 shrink-0">
									<PlayButton serverId={selectedId} disabled={busy || !settings.nickname || !settings.installPath || !selectedServer || selectedServer.password} />
								</div>
							</div>
						)}
					</div>
				</main>
			) : page === "news" ? (
				<main className="min-h-0 min-w-0 flex-1 overflow-y-auto bg-panel px-8 py-7"><TelegramNews /></main>
			) : <SoonPage title={t.nav[page]} icon={page} />}
			{(settingsOpen || showInstallPrompt) && (
				<ModalShell head={<h2 id="launcher-settings-title" className="flex items-center gap-2.5 text-[15px] font-bold">
					<Icon name={showInstallPrompt ? "folder" : "settings"} className="h-5 w-5 text-pink" />
					{showInstallPrompt ? t.installPath : t.nav.settings}
				</h2>} sectionLabel={t.general} onClose={showInstallPrompt ? () => setInstallPromptDismissed(true) : closeSettings}
					labelId="launcher-settings-title" closeLabel={t.window.close}>
					<h3 className="mb-2 text-[14px] font-bold">{t.installPath}</h3>
					<p className="mb-4 text-[13px] text-haze">{t.installHint}</p>
					<GameSetup path={settings?.installPath ?? ""} disabled={busy} />
					{settings?.installPath && (
						<div className="mt-5 flex items-center gap-3">
							<button type="button" disabled={busy} onClick={launcher.verifyFiles}
								className="h-12 shrink-0 rounded-md bg-raise px-3 text-[13px] font-bold enabled:hover:bg-pink disabled:opacity-40">
								{t.verifyFiles}
							</button>
							{installing ? <InstallProgress {...install} /> : install.stage === "verified" &&
								<span role="status" className="text-[13px] text-online">{t.filesVerified}</span>}
						</div>
					)}
				</ModalShell>
			)}
			{error && (
				<div role="alert" className="fixed bottom-5 right-5 z-40 flex max-w-sm items-center gap-3 rounded-lg border border-line bg-row p-4 text-[13px] text-cream">
					<Icon name="alert" className="h-4 w-4 shrink-0 text-pink" />
					<div className="min-w-0 flex-1">
						{error.package && <strong className="block">{t.installPackages[error.package]}</strong>}
						<span>{t.errors[error.code] ?? t.errors.create_process}</span>
						{error.detail && <span className="block break-all text-haze">{error.detail}</span>}
					</div>
					<button type="button" aria-label={t.window.close} onClick={() => useSettingsStore.setState({ error: null })}>
						<Icon name="close" className="h-4 w-4 text-haze" />
					</button>
				</div>
			)}
		</div>
	);
}
