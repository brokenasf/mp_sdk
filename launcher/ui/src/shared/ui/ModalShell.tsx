import { useEffect, type ReactNode } from "react";
import { Icon } from "./Icon.tsx";

export function ModalShell({ head, sectionLabel, onClose, children, labelId, closeLabel }: {
	head: ReactNode; sectionLabel: string;
	onClose: () => void; children: ReactNode;
	labelId: string; closeLabel: string;
}) {
	useEffect(() => {
		const onKey = (event: KeyboardEvent) => {
			if (event.key === "Escape") onClose();
		};
		window.addEventListener("keydown", onKey);
		return () => window.removeEventListener("keydown", onKey);
	}, [onClose]);

	return (
		<div className="fixed inset-0 z-30 flex items-center justify-center bg-black/60 p-8" onMouseDown={(event) => {
			if (event.target === event.currentTarget) onClose();
		}}>
			<div role="dialog" aria-modal="true" aria-labelledby={labelId} className="flex h-full max-h-[620px] w-full max-w-[920px] overflow-hidden rounded-xl border border-line bg-panel shadow-2xl shadow-black/60">
				<aside className="flex w-[200px] shrink-0 flex-col border-r border-line bg-ink px-5 pb-5 pt-6">
					<div className="border-b border-line pb-4">{head}</div>
					<div className="mt-4 flex items-center gap-2.5 py-1.5 text-[13px] font-semibold text-cream">
						<Icon name="sort" className="h-4 w-4 text-pink" />{sectionLabel}
					</div>
				</aside>
				<div className="relative min-w-0 flex-1">
					<button type="button" autoFocus aria-label={closeLabel} onClick={onClose}
						className="absolute right-4 top-4 z-10 flex h-8 w-8 items-center justify-center rounded-md border border-line text-haze hover:text-cream">
						<Icon name="close" className="h-4 w-4" />
					</button>
					<div className="h-full overflow-y-auto px-7 py-7 pr-16">{children}</div>
				</div>
			</div>
		</div>
	);
}
