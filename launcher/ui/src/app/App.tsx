import { useEffect, useRef } from "react";
import { useSettingsStore } from "../entities/settings/model/useSettingsStore.ts";
import { launcher } from "../shared/api/requests.ts";
import { LangProvider, resolveLang } from "../shared/i18n/lang.tsx";
import { LauncherWindow } from "./ui/LauncherWindow.tsx";

export function App() {
	const language = useSettingsStore((state) => state.settings?.language ?? "");
	const ready = useRef(false);
	useEffect(() => {
		if (!ready.current) {
			ready.current = true;
			launcher.ready();
		}
	}, []);
	return <LangProvider lang={resolveLang(language)}><LauncherWindow /></LangProvider>;
}
