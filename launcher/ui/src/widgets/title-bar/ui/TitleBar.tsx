import { useEffect } from "react";
import { launcher } from "../../../shared/api/requests.ts";
import { useLang } from "../../../shared/i18n/lang.tsx";
import { Icon, type IconName } from "../../../shared/ui/Icon.tsx";

// Height of the strip (h-7): every page and full-window screen keeps its own controls below it.
const k_strip_height = 28;

function WindowButton({ icon, title, onClick, danger }: { icon: IconName; title: string; onClick: () => void; danger?: boolean }) {
	return (
		<button type="button" title={title} onClick={onClick}
			className={`pointer-events-auto flex h-7 w-10 items-center justify-center text-haze transition-colors hover:text-cream ${danger ? "hover:bg-pink" : "hover:bg-white/10"}`}>
			<Icon name={icon} className="h-3.5 w-3.5" />
		</button>
	);
}

// The window has no system frame (launcher/app/window.hpp): a press on the empty top strip moves the window, and «minimize»
// and «close» sit in its right corner, as in the reference. The strip itself lets clicks through, so a control that reaches
// into it still works; the press that starts a drag goes no further (an open modal does not take it for an outside click).
export function TitleBar() {
	const { t } = useLang();
	useEffect(() => {
		const down = (event: MouseEvent) => {
			if (event.button !== 0 || event.clientY >= k_strip_height) return;
			if (event.target instanceof Element && event.target.closest("button, a, input, select, textarea, label")) return;
			event.preventDefault();
			event.stopPropagation();
			launcher.windowDrag();
		};
		window.addEventListener("mousedown", down, true);
		return () => window.removeEventListener("mousedown", down, true);
	}, []);

	return (
		<div className="pointer-events-none fixed inset-x-0 top-0 z-[60] flex h-7 justify-end">
			<WindowButton icon="minimize" title={t.window.minimize} onClick={() => launcher.windowMinimize()} />
			<WindowButton icon="close" title={t.window.close} onClick={() => launcher.windowClose()} danger />
		</div>
	);
}
