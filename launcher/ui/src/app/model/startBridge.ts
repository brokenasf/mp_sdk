import { useSettingsStore } from "../../entities/settings/model/useSettingsStore.ts";
import { subscribe } from "../../shared/api/bridge.ts";
import { parseTelegramPosts } from "../../shared/lib/telegram.ts";

export function startBridge() {
	subscribe((message) => {
		switch (message.type) {
			case "settings":
				useSettingsStore.setState((state) => ({
					settings: message,
					error: null,
					install: state.install?.stage === "verified" && state.settings?.installPath !== message.installPath
						? { ...state.install, stage: "idle" } : state.install,
				}));
				break;
			case "news":
				useSettingsStore.setState({ posts: parseTelegramPosts(message.html) });
				break;
			case "servers":
				useSettingsStore.setState((state) => ({
					servers: message.items ?? state.servers,
					serversLoading: false,
					serversUnavailable: message.items === null,
				}));
				break;
			case "server.ping":
				useSettingsStore.setState((state) => ({ pings: { ...state.pings, [message.serverId]: message.latency } }));
				break;
			case "install.progress":
				useSettingsStore.setState({ install: message, error: null });
				break;
			case "launch.stage":
				useSettingsStore.setState((state) => ({
					launch: { stage: message.stage, serverId: message.serverId ?? state.launch.serverId },
					error: null,
				}));
				break;
			case "error":
				useSettingsStore.setState({ error: message });
				break;
		}
	});
}
