import type { Incoming, Outgoing, Settings } from "./protocol.ts";

export function createStub(deliver: (message: Incoming) => void) {
	const settings: Settings = { language: "", nickname: "", address: "127.0.0.1", port: 27020, executables: {}, allowSecondGame: false };
	let canPlay = true;
	return (message: Outgoing) => {
		if (message.type === "ready") {
			deliver({ type: "settings", ...settings });
			deliver({ type: "news", html: "" });
			deliver({ type: "launch", stage: "idle", runningGames: 0, canPlay, canRefresh: canPlay });
		}
		if (message.type === "ready" || message.type === "games.refresh") {
			deliver({ type: "games", items: ["Sandbox", "Sandbox Input"] });
		} else if (message.type === "game.pick") {
			settings.executables = { ...settings.executables, [message.game]: `C:\\Games\\${message.game}\\mp_adapter_sandbox.exe` };
			deliver({ type: "settings", ...settings });
		} else if (message.type === "nickname.set") {
			settings.nickname = message.nickname;
			deliver({ type: "settings", ...settings });
		} else if (message.type === "secondGame.set") {
			settings.allowSecondGame = message.allow;
			deliver({ type: "settings", ...settings });
		} else if (message.type === "play" && canPlay) {
			canPlay = false;
			deliver({ type: "launch", stage: "downloading", runningGames: 0, canPlay, canRefresh: canPlay });
			window.setTimeout(() => {
				canPlay = true;
				deliver({ type: "launch", stage: "idle", runningGames: 0, canPlay, canRefresh: canPlay });
			}, 500);
		}
	};
}
