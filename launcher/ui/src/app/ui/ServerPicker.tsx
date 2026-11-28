import { useEffect, useId, useRef, useState } from "react";
import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { launcher } from "../../shared/api/requests.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { Icon } from "../../shared/ui/Icon.tsx";

export function refreshServers() {
	if (useSettingsStore.getState().serversLoading) return;
	useSettingsStore.setState({ serversLoading: true });
	launcher.refreshServers();
}

export function ServerPicker({ selectedId, onSelect }: { selectedId: string; onSelect: (id: string) => void }) {
	const { lang, t } = useLang();
	const servers = useSettingsStore((state) => state.servers);
	const loading = useSettingsStore((state) => state.serversLoading);
	const unavailable = useSettingsStore((state) => state.serversUnavailable);
	const ping = useSettingsStore((state) => state.pings[selectedId]);
	const number = new Intl.NumberFormat(lang);
	const selectedServer = servers.find((server) => server.id === selectedId);
	const [open, setOpen] = useState(false);
	const root = useRef<HTMLDivElement>(null);
	const trigger = useRef<HTMLButtonElement>(null);
	const panelId = useId();
	const titleId = useId();

	useEffect(() => {
		if (!open) return;
		const outside = (event: PointerEvent) => {
			if (event.target instanceof Node && !root.current?.contains(event.target)) setOpen(false);
		};
		document.addEventListener("pointerdown", outside);
		return () => document.removeEventListener("pointerdown", outside);
	}, [open]);

	const close = () => {
		setOpen(false);
		trigger.current?.focus();
	};

	return (
		<div ref={root} className="relative w-52 shrink-0" onBlur={(event) => {
			if (event.relatedTarget && !event.currentTarget.contains(event.relatedTarget)) setOpen(false);
		}} onKeyDown={(event) => {
			if (open && event.key === "Escape") {
				event.stopPropagation();
				close();
			}
		}}>
			<button ref={trigger} type="button" aria-expanded={open} aria-controls={open ? panelId : undefined}
				onClick={() => setOpen(!open)}
				className="flex h-12 w-full items-center gap-2 rounded-md bg-row px-4 text-[13px] font-bold transition-colors hover:bg-raise">
				<span className="min-w-0 flex-1 truncate text-left">{selectedServer?.name ?? t.serverList}</span>
				{selectedServer?.password && <span title={t.serverLocked}><Icon name="lock" /></span>}
				{selectedServer && <span className="text-xs tabular-nums text-online">{number.format(selectedServer.online)}</span>}
				<Icon name="chevronDown" className={`h-4 w-4 shrink-0 text-haze motion-safe:transition-transform ${open ? "rotate-180" : ""}`} />
			</button>
			{open && <section id={panelId} aria-labelledby={titleId}
				className="absolute bottom-full right-0 z-20 mb-2 flex max-h-[min(26rem,65vh)] w-72 flex-col gap-2 rounded-lg border border-line bg-panel p-3 shadow-xl">
				<div className="flex shrink-0 items-center justify-between gap-2">
					<h2 id={titleId} className="text-[13px] font-bold">{t.serverList}</h2>
					<button type="button" aria-label={t.refreshServers} title={t.refreshServers} disabled={loading}
						className="rounded-md p-1.5 text-haze hover:bg-raise hover:text-cream disabled:opacity-40" onClick={() => {
							refreshServers();
							if (selectedId) launcher.pingServer(selectedId);
						}}>
						<Icon name="refresh" className={`h-4 w-4 ${loading ? "motion-safe:animate-spin" : ""}`} />
					</button>
				</div>
				{unavailable && <p role="status" className="text-xs text-haze">{servers.length ? t.staleServers : t.serversUnavailable}</p>}
				{loading && !servers.length && <p role="status" className="text-xs text-haze">{t.loading}</p>}
				<div className="min-h-0 space-y-1.5 overflow-y-auto px-1 py-1">
					{servers.map((server) => {
						const selected = selectedId === server.id;
						return (
							<button key={server.id} type="button" title={server.id} aria-pressed={selected}
								onClick={() => {
									onSelect(server.id);
									close();
								}}
								className={`flex w-full items-center gap-2 rounded-md border bg-row px-3 py-2 text-left text-[13px] hover:bg-raise focus-visible:ring-1 focus-visible:ring-pink ${selected ? "border-pink" : "border-transparent"}`}>
								<span className="min-w-0 flex-1">
									<span className="block truncate font-semibold">{server.name}</span>
									{selected && <span className="block truncate text-[11px] text-haze">{server.id}</span>}
								</span>
								{server.password && <span title={t.serverLocked}><Icon name="lock" className="h-3.5 w-3.5 text-haze" /></span>}
								<span className="shrink-0 text-xs tabular-nums">
									<span className="text-online">{number.format(server.online)}</span><span className="text-haze"> / {number.format(server.capacity)}</span>
								</span>
								{selected && <span className="shrink-0 text-xs text-haze" title={t.ping}>
									{ping === undefined ? "…" : ping === null ? "—" : `${ping} ${t.milliseconds}`}
								</span>}
							</button>
						);
					})}
				</div>
			</section>}
		</div>
	);
}
