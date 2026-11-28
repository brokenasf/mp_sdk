import { Icon, type IconName } from "../../../shared/ui/Icon.tsx";

export function NavItem({ icon, label, active = false, badge, onClick }: {
	icon: IconName; label: string; active?: boolean; badge?: string; onClick: () => void;
}) {
	return (
		<button type="button" aria-current={active ? "page" : undefined} onClick={onClick}
			className={`flex w-full items-center gap-3 rounded-md px-3 py-[7px] text-left text-[13px] font-semibold transition-colors ${
				active ? "text-cream" : "text-haze hover:text-cream"}`}>
			<Icon name={icon} className={`h-4 w-4 ${active ? "text-pink" : ""}`} />
			<span>{label}</span>
			{badge && <span className="rounded bg-pink px-1.5 py-px text-[10px] font-bold text-cream">{badge}</span>}
		</button>
	);
}
