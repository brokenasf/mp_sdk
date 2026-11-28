import type { CSSProperties } from "react";
import type { InstallProgress } from "../../shared/api/protocol.ts";
import { Logo } from "../../shared/brand/logo.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { TitleBar } from "../../widgets/title-bar/ui/TitleBar.tsx";

export function LauncherStartup({ done, total, stage }: InstallProgress) {
	const { lang, t } = useLang();
	const downloading = stage === "restoring" && total > 0;
	const ratio = downloading ? Math.min(1, done / total) : 0;
	const percent = Math.floor(ratio * 100);
	const label = downloading ? t.launcherUpdate.download : t.launcherUpdate.check;
	const percentage = new Intl.NumberFormat(lang, { style: "percent" }).format(percent / 100);

	return (
		<div className="flex h-screen select-none flex-col bg-night font-body text-cream">
			<TitleBar />
			<main className="grid flex-1 place-items-center px-6 pt-7">
				<div className="flex flex-col items-center gap-7 text-center">
					<div role="progressbar" aria-label={label} aria-valuenow={downloading ? percent : undefined}
						className="relative grid h-32 w-32 place-items-center rounded-full bg-raise">
						<div aria-hidden="true" className={`launcher-update-ring ${downloading ? "" : "motion-safe:animate-spin"}`}
							style={{ "--launcher-update-fill": downloading ? `${ratio * 100}%` : "27%" } as CSSProperties} />
						<div className="absolute inset-1 rounded-full bg-night" />
						{downloading
							? <span aria-hidden="true" className="relative text-3xl font-extrabold tabular-nums tracking-tight">{percentage}</span>
							: <Logo variant="mark" className="relative h-10" />}
					</div>
					<p role="status" className="text-sm font-semibold text-haze">{label}</p>
				</div>
			</main>
		</div>
	);
}
