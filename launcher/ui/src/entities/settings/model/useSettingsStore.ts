import { create } from "zustand";
import type { LaunchStage, Settings } from "../../../shared/api/protocol.ts";

import type { TelegramPost } from "../../../shared/lib/telegram.ts";

interface LauncherState {
	settings: Settings | null;
	posts: TelegramPost[] | null;
	games: string[];
	loading: boolean;
	launch: LaunchStage;
	runningGames: number;
	canPlay: boolean;
	canRefresh: boolean;
	error: string | null;
}

export const useSettingsStore = create<LauncherState>(() => ({
	settings: null,
	posts: null,
	games: [],
	loading: true,
	launch: "idle",
	runningGames: 0,
	canPlay: false,
	canRefresh: false,
	error: null,
}));
