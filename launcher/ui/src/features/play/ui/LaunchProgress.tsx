import type { LaunchProgress as Progress } from "../../../shared/api/protocol.ts";
import { useLang } from "../../../shared/i18n/lang.tsx";
import { Icon } from "../../../shared/ui/Icon.tsx";

export function LaunchProgress({ stage }: Progress) {
	const { t } = useLang();
	if (stage === "idle") return null;
	return (
		<div className="flex h-12 min-w-0 flex-1 items-center gap-3 rounded-md bg-row px-3">
			<Icon name="refresh" className="h-4 w-4 shrink-0 text-pink motion-safe:animate-spin" />
			<span role="status" className="truncate text-[11px] font-semibold">{t.launchStages[stage]}</span>
		</div>
	);
}
