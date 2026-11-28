import { launcher } from "../../../shared/api/requests.ts";
import { useLang } from "../../../shared/i18n/lang.tsx";

export function PlayButton({ disabled, serverId }: { disabled: boolean; serverId: string }) {
	const { t } = useLang();
	return (
		<button type="button" onClick={() => launcher.play(serverId)} disabled={disabled}
			className="flex h-12 w-full items-center justify-center rounded-md bg-raise text-[13px] font-extrabold uppercase text-cream transition-colors hover:bg-pink disabled:opacity-40 disabled:hover:bg-raise">
			{t.play}
		</button>
	);
}
