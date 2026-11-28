import type { InstallProgress as Progress } from "../../../shared/api/protocol.ts";
import { useLang } from "../../../shared/i18n/lang.tsx";
import { Icon } from "../../../shared/ui/Icon.tsx";

function formatBytes(bytes: number, locale: string) {
	const units = ["byte", "kilobyte", "megabyte", "gigabyte"];
	const index = bytes >= 1 ? Math.min(units.length - 1, Math.floor(Math.log10(bytes) / 3)) : 0;
	return new Intl.NumberFormat(locale, {
		style: "unit", unit: units[index], maximumFractionDigits: bytes >= 1000 ? 2 : 0,
	}).format(bytes / 1000 ** index);
}

export function InstallProgress({ package: pack, stage, done, total }: Progress) {
	const { lang, t } = useLang();
	if (stage === "idle" || stage === "verified") return null;
	const ratio = total > 0 ? Math.min(1, done / total) : undefined;
	const percent = ratio === undefined ? undefined : Math.min(100, Math.floor(done * 1000 / total) / 10);
	const percentFormat = new Intl.NumberFormat(lang, { style: "percent", maximumFractionDigits: 1 });
	const amount = percent === undefined ? undefined : `${formatBytes(done, lang)} / ${formatBytes(total, lang)}`;
	const percentText = percent === undefined ? undefined : percent === 0 && done > 0
		? `<${percentFormat.format(0.001)}` : percentFormat.format(percent / 100);
	const label = `${t.installPackages[pack]} · ${t.installStages[stage]}`;
	return (
		<div className="flex h-12 min-w-0 flex-1 items-center gap-3 rounded-md bg-row px-3">
			<Icon name={stage === "restoring" ? "download" : "refresh"} className={
				`h-4 w-4 shrink-0 text-pink ${stage === "restoring" ? "" : "motion-safe:animate-spin"}`} />
			<div className="min-w-0 flex-1 space-y-1.5">
				<div className="flex justify-between gap-2 text-[11px] font-semibold">
					<span role="status" className="truncate" title={label}>{label}</span>
					{percentText !== undefined && (
						<span className="shrink-0 whitespace-nowrap tabular-nums text-haze">{amount} · {percentText}</span>
					)}
				</div>
				<div role="progressbar" aria-label={label} aria-valuenow={percent} aria-valuetext={percentText} className="h-1 overflow-hidden rounded-full bg-raise">
					<div className={`h-full rounded-full bg-pink motion-safe:transition-[width] ${percent === undefined ? "w-1/3 motion-safe:animate-pulse" : ""}`}
						style={ratio === undefined ? undefined : { width: `${ratio * 100}%`, minWidth: done > 0 ? 2 : 0 }} />
				</div>
			</div>
		</div>
	);
}
