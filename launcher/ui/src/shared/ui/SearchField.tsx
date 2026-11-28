import { Icon } from "./Icon.tsx";

// The search box of the news and mods pages.
export function SearchField({ value, placeholder, onChange }: { value: string; placeholder: string; onChange: (value: string) => void }) {
	return (
		<label className="flex h-12 min-w-0 flex-1 items-center gap-3 rounded-md bg-row px-4 focus-within:ring-1 focus-within:ring-line">
			<Icon name="search" className="h-4 w-4 shrink-0 text-haze" />
			<input value={value} aria-label={placeholder} placeholder={placeholder} spellCheck={false} onChange={(event) => onChange(event.target.value)}
				className="min-w-0 flex-1 bg-transparent text-[13px] text-cream outline-none placeholder:text-haze focus-visible:ring-0 focus-visible:ring-offset-0" />
		</label>
	);
}
