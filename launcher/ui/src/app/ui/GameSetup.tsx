import { useState } from "react";
import { launcher } from "../../shared/api/requests.ts";
import { useLang } from "../../shared/i18n/lang.tsx";
import { Icon } from "../../shared/ui/Icon.tsx";

export function GameSetup({ path, disabled }: { path: string; disabled: boolean }) {
	const { t } = useLang();
	return (
		<div className="flex min-w-0 flex-wrap items-center gap-2">
			<div className="flex h-12 min-w-0 flex-1 items-center gap-3 rounded-md bg-row px-4 text-[13px]">
				<Icon name="folder" className="h-4 w-4 shrink-0 text-haze" />
				<span className="truncate" title={path}>{path || t.noInstallPath}</span>
			</div>
			<button type="button" disabled={disabled} className="h-12 shrink-0 rounded-md bg-raise px-3 text-[13px] font-bold enabled:hover:bg-pink disabled:opacity-40"
				onClick={launcher.pickInstallFolder}>{t.chooseGame}</button>
		</div>
	);
}

export function NicknameInput({ savedNickname }: { savedNickname: string }) {
	const { t } = useLang();
	const [nickname, setNickname] = useState(savedNickname);
	const valid = /^[A-Za-z0-9_]{3,24}$/.test(nickname);
	return (
		<label className="group flex h-12 min-w-0 flex-1 cursor-text items-center gap-3 rounded-md border border-transparent bg-row px-3 transition-colors hover:border-line focus-within:border-pink/50">
			<span className="grid h-8 w-8 shrink-0 place-items-center rounded-md bg-raise text-haze group-focus-within:text-pink">
				<Icon name="user" />
			</span>
			<span className="flex min-w-0 flex-1 flex-col gap-0.5">
				<span className="truncate text-[11px] font-semibold leading-none text-haze">{t.nickname}</span>
				<input value={nickname} maxLength={24} placeholder="Name_Surname" title={t.nicknameHint}
				aria-invalid={nickname.length > 0 && !valid}
				onChange={(event) => setNickname(event.target.value)}
				onBlur={() => {
					if (valid && nickname !== savedNickname) launcher.saveNickname(nickname);
				}}
				onKeyDown={(event) => {
					if (event.key === "Enter") event.currentTarget.blur();
				}}
					className="w-full min-w-0 select-text border-0 bg-transparent p-0 text-[13px] font-bold leading-4 text-cream placeholder:font-medium placeholder:text-haze/70 focus-visible:ring-0 focus-visible:ring-offset-0 aria-[invalid=true]:text-pink" />
			</span>
			<Icon name="edit" className="h-3.5 w-3.5 shrink-0 text-haze group-focus-within:text-pink" />
		</label>
	);
}
