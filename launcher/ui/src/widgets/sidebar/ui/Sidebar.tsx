import { Logo } from "../../../shared/brand/logo.ts";
import { useLang } from "../../../shared/i18n/lang.tsx";
import { Icon } from "../../../shared/ui/Icon.tsx";
import { NavItem } from "./NavItem.tsx";

export type Page = "play" | "news" | "mods";
type Destination = Page | "settings";
const menuGroups: Destination[][] = [
	["play", "news"],
	["mods", "settings"],
];

export function Sidebar({ page, nickname, onNavigate }: {
	page: Page;
	nickname: string;
	onNavigate: (target: Destination) => void;
}) {
	const { t } = useLang();
	return (
		<aside className="flex w-[220px] shrink-0 flex-col border-r border-line bg-ink">
			<div className="px-5 pb-5 pt-7"><Logo className="h-[22px]" /></div>
			<div className="relative flex items-center gap-2.5 px-5 py-2">
				<span className="absolute -left-1.5 top-1/2 h-3.5 w-4 -translate-y-1/2 rounded-full bg-pink" />
				<Logo variant="mark" className="h-6" />
				<span className="text-[13px] font-bold">Orvex RP</span>
			</div>
			<nav className="mt-5 flex-1 space-y-5 px-2">
				{menuGroups.map((group) => (
					<div key={group[0]} className="space-y-0.5">
						{group.map((target) => (
							<NavItem key={target} icon={target} label={t.nav[target]} active={page === target}
								onClick={() => onNavigate(target)} />
						))}
					</div>
				))}
			</nav>
			<button type="button" aria-haspopup="dialog" onClick={() => onNavigate("settings")}
				className="flex items-center gap-3 border-t border-line px-5 py-4 text-left hover:bg-row">
				<span aria-hidden="true" className="flex h-7 w-7 shrink-0 items-center justify-center rounded-full bg-raise text-xs font-bold uppercase">
					{nickname ? nickname[0] : <Icon name="user" className="h-4 w-4 text-haze" />}
				</span>
				<span className="truncate text-[13px] font-semibold" title={nickname || t.nickname}>{nickname || t.nickname}</span>
			</button>
		</aside>
	);
}
