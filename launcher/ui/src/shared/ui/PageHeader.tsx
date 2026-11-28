import type { ReactNode } from "react";
import { Icon, type IconName } from "./Icon.tsx";

// The head of a page as in the reference: a pink icon and the title, the subtitle, an optional action on the right and a
// line under it.
export function PageHeader({ icon, title, subtitle, action }: { icon: IconName; title: string; subtitle: string; action?: ReactNode }) {
	return (
		<header className="mb-5 flex items-end gap-4 border-b border-line pb-4">
			<div className="min-w-0 flex-1">
				<h2 className="flex items-center gap-2.5 text-[16px] font-bold text-cream">
					<Icon name={icon} className="h-5 w-5 text-pink" />{title}
				</h2>
				<p className="mt-2 text-[13px] text-haze">{subtitle}</p>
			</div>
			{action}
		</header>
	);
}
