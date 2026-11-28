import type { Incoming, Outgoing, Settings } from "./protocol.ts";

export function createStub(deliver: (message: Incoming) => void) {
	const settings: Settings = { nickname: localStorage.getItem("orvex-preview-nickname") ?? "", installPath: "", language: "" };
	return (message: Outgoing) => {
		switch (message.type) {
			case "ready":
				deliver({ type: "settings", ...settings });
				deliver({ type: "install.progress", package: "launcher", stage: "idle", done: 0, total: 0 });
				deliver({ type: "news", html: "" });
				deliver({ type: "servers", items: null });
				break;
			case "servers.refresh":
				deliver({ type: "servers", items: null });
				break;
			case "servers.ping":
				deliver({ type: "server.ping", serverId: message.serverId, latency: null });
				break;
			case "nickname.set":
				localStorage.setItem("orvex-preview-nickname", message.nickname);
				settings.nickname = message.nickname;
				deliver({ type: "settings", ...settings });
				break;
			case "news.open":
				window.open(message.id ? "https://t.me/orvexmp/" + message.id : "https://t.me/orvexmp", "_blank", "noopener,noreferrer");
				break;
			case "pickInstallFolder":
			case "verifyFiles":
			case "play":
				deliver({ type: "error", code: "native_only" });
				break;
		}
	};
}
