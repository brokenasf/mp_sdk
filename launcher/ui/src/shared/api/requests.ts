import { send } from "./bridge.ts";

export const launcher = {
	ready: () => send({ type: "ready" }),
	refreshGames: () => send({ type: "games.refresh" }),
	pickExecutable: (game: string) => send({ type: "game.pick", game }),
	play: (game: string, address: string, port: number, nickname: string) => send({ type: "play", game, address, port, nickname }),
	saveNickname: (nickname: string) => send({ type: "nickname.set", nickname }),
	allowSecondGame: (allow: boolean) => send({ type: "secondGame.set", allow }),
	openNews: (id?: number) => send({ type: "news.open", id }),
	windowDrag: () => send({ type: "window.drag" }),
	windowMinimize: () => send({ type: "window.minimize" }),
	windowClose: () => send({ type: "window.close" }),
};
