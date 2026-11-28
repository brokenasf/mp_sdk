export type Language = "" | "ru" | "en";

export interface Settings {
	nickname: string;
	language: Language;
	executables: Record<string, string>;
	address: string;
	port: number;
	allowSecondGame: boolean;
}

export type LaunchStage = "idle" | "downloading" | "starting" | "in_game";

export type Incoming =
	| ({ type: "settings" } & Settings)
	| { type: "news"; html: string }
	| { type: "games.loading" }
	| { type: "games"; items: string[] }
	| { type: "launch"; stage: LaunchStage; runningGames: number; canPlay: boolean; canRefresh: boolean }
	| { type: "error"; code: string };

export type Outgoing =
	| { type: "ready" | "games.refresh" | "window.drag" | "window.minimize" | "window.close" }
	| { type: "game.pick"; game: string }
	| { type: "nickname.set"; nickname: string }
	| { type: "secondGame.set"; allow: boolean }
	| { type: "news.open"; id?: number }
	| { type: "play"; game: string; address: string; port: number; nickname: string };
