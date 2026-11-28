import { create } from "zustand";
import type { ArizonaServer, InstallProgress, LaunchProgress, LauncherError, Settings } from "../../../shared/api/protocol.ts";
import type { TelegramPost } from "../../../shared/lib/telegram.ts";

interface LauncherStore {
	settings: Settings | null;
	posts: TelegramPost[] | null;
	error: LauncherError | null;
	install: InstallProgress | null;
	launch: LaunchProgress;
	servers: ArizonaServer[];
	serversLoading: boolean;
	serversUnavailable: boolean;
	pings: Partial<Record<string, number | null>>;
}

export const useSettingsStore = create<LauncherStore>(() => ({
	settings: null,
	posts: null,
	error: null,
	install: null,
	launch: { stage: "idle", serverId: "" },
	servers: [],
	serversLoading: true,
	serversUnavailable: false,
	pings: {},
}));
