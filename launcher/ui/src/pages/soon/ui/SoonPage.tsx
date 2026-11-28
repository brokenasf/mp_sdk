import { useLang } from "../../../shared/i18n/lang.tsx";
import { Icon, type IconName } from "../../../shared/ui/Icon.tsx";

// A menu item that has nothing yet (an external link without a URL).
export function SoonPage({ title, icon }: { title: string; icon: IconName }) {
	const { t } = useLang();
	return (
		<div className="flex flex-1 flex-col items-center justify-center gap-3 bg-panel text-center">
			<span className="flex h-14 w-14 items-center justify-center rounded-full bg-row text-pink">
				<Icon name={icon} className="h-6 w-6" />
			</span>
			<h2 className="text-[18px] font-extrabold uppercase text-cream">{title}</h2>
			<p className="flex items-center gap-1.5 text-[13px] text-haze">
				<Icon name="clock" className="h-4 w-4" />
				{t.soonTitle} · {t.soonText}
			</p>
		</div>
	);
}
