import { useEffect, useRef } from "react";
import { useSettingsStore } from "../entities/settings/model/useSettingsStore.ts";
import { launcher } from "../shared/api/requests.ts";
import { LangProvider, resolveLang } from "../shared/i18n/lang.tsx";
import { LauncherWindow } from "./ui/LauncherWindow.tsx";
import { LauncherStartup } from "./ui/LauncherStartup.tsx";

export function App() {
	const language = useSettingsStore((store) => store.settings?.language ?? "");
	const install = useSettingsStore((store) => store.install);
	const ready = useRef(false);
	useEffect(() => {
		if (!ready.current) {
			ready.current = true;
			launcher.ready();
		}
	}, []);
	if (!install) return null;
	return (
		<LangProvider lang={resolveLang(language)}>
			{install.package === "launcher" && install.stage !== "idle"
				? <LauncherStartup {...install} />
				: <LauncherWindow install={install} />}
		</LangProvider>
	);
}
