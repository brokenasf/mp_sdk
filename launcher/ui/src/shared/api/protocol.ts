export type Language = "" | "ru" | "en";

export interface Settings {
	nickname: string;
	language: Language;
	installPath: string;
}

export type InstallPackage = "game" | "multiplayer" | "launcher";

export interface InstallProgress {
	package: InstallPackage;
	stage: "idle" | "verified" | "manifest" | "checking" | "restoring";
	done: number;
	total: number;
}

export type LaunchStage = "idle" | "starting" | "injecting" | "in_game";

export interface LaunchProgress {
	stage: LaunchStage;
	serverId: string;
}

export interface LauncherError {
	code: string;
	package?: InstallPackage;
	detail?: string;
}

export interface ArizonaServer {
	id: string;
	name: string;
	online: number;
	capacity: number;
	password: boolean;
}

export type Incoming =
	| ({ type: "settings" } & Settings)
	| { type: "news"; html: string }
	| { type: "servers"; items: ArizonaServer[] | null }
	| { type: "server.ping"; serverId: string; latency: number | null }
	| ({ type: "install.progress" } & InstallProgress)
	| { type: "launch.stage"; stage: LaunchStage; serverId?: string }
	| ({ type: "error" } & LauncherError);

export type Outgoing =
	| { type: "ready" | "pickInstallFolder" | "verifyFiles" | "servers.refresh" | "window.drag" | "window.minimize" | "window.close" }
	| { type: "play" | "servers.ping"; serverId: string }
	| { type: "nickname.set"; nickname: string }
	| { type: "news.open"; id?: number };
