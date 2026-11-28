import { send } from "./bridge.ts";

export const launcher = {
	ready: () => send({ type: "ready" }),
	saveNickname: (nickname: string) => send({ type: "nickname.set", nickname }),
	pickInstallFolder: () => send({ type: "pickInstallFolder" }),
	verifyFiles: () => send({ type: "verifyFiles" }),
	refreshServers: () => send({ type: "servers.refresh" }),
	pingServer: (serverId: string) => send({ type: "servers.ping", serverId }),
	play: (serverId: string) => send({ type: "play", serverId }),
	windowDrag: () => send({ type: "window.drag" }),
	windowMinimize: () => send({ type: "window.minimize" }),
	windowClose: () => send({ type: "window.close" }),
	openNews: (id?: number) => send({ type: "news.open", id }),
};
