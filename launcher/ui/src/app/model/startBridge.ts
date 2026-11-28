import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { subscribe } from "../../shared/api/bridge.ts";

import { parseTelegramPosts } from "../../shared/lib/telegram.ts";

export function startBridge() {
	subscribe((message) => {
		switch (message.type) {
			case "settings":
				useSettingsStore.setState({ settings: message, error: null });
				break;
			case "news":
				useSettingsStore.setState({ posts: parseTelegramPosts(message.html) });
				break;
			case "games.loading":
				useSettingsStore.setState({ loading: true, error: null });
				break;
			case "games":
				useSettingsStore.setState({ games: message.items, loading: false });
				break;
			case "launch":
				useSettingsStore.setState({ launch: message.stage, runningGames: message.runningGames,
					canPlay: message.canPlay, canRefresh: message.canRefresh, error: null });
				break;
			case "error":
				useSettingsStore.setState({ error: message.code });
				break;
		}
	});
}
