// Line icons of the menu and the cards (24x24, stroke = currentColor).
const paths = {
	play: "M6 9h4M8 7v4M15 9h.01M18 11h.01M7.5 5h9a4.5 4.5 0 0 1 4.4 5.5l-1 4.4A2.5 2.5 0 0 1 15.5 16l-1.2-1.5h-4.6L8.5 16a2.5 2.5 0 0 1-4.4-1.1l-1-4.4A4.5 4.5 0 0 1 7.5 5Z",
	news: "M5 5h11v14H6a1 1 0 0 1-1-1V5ZM16 9h3v9a1 1 0 0 1-1 1h-2M8 9h5M8 12h5M8 15h3",
	donate: "M4 7h14a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H6a2 2 0 0 1-2-2V7Zm0 0 2-3h10l2 3M16 13h.01",
	mods: "M4 4h7v7H4zM13 4h7v7h-7zM4 13h7v7H4zM13 13h7v7h-7z",
	settings: "M12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6ZM19 12a7 7 0 0 0-.1-1.2l2-1.5-2-3.4-2.3.9a7 7 0 0 0-2-1.2L14 3h-4l-.5 2.6a7 7 0 0 0-2 1.2l-2.4-.9-2 3.4 2 1.5a7 7 0 0 0 0 2.4l-2 1.5 2 3.4 2.4-.9a7 7 0 0 0 2 1.2L10 21h4l.5-2.6a7 7 0 0 0 2-1.2l2.4.9 2-3.4-2-1.5c.1-.4.1-.8.1-1.2Z",
	user: "M12 12a4 4 0 1 0 0-8 4 4 0 0 0 0 8ZM5 20a7 7 0 0 1 14 0",
	bolt: "M13 3 6 13h5l-1 8 7-10h-5z",
	chevron: "m9 6 6 6-6 6",
	heart: "M12 20s-7-4.4-7-10a4 4 0 0 1 7-2.6A4 4 0 0 1 19 10c0 5.6-7 10-7 10Z",
	comment: "M5 5h14v10H10l-4 4v-4H5z",
	eye: "M2.5 12S6 5.5 12 5.5 21.5 12 21.5 12 18 18.5 12 18.5 2.5 12 2.5 12ZM12 9.5a2.5 2.5 0 1 0 0 5 2.5 2.5 0 0 0 0-5Z",
	fire: "M12 21a6 6 0 0 0 6-6c0-4-3-6-4-9-2 2-2 4-2 5-1-1-2-2-2-4-2 2-4 5-4 8a6 6 0 0 0 6 6Z",
	folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
	check: "m5 12 5 5 9-10",
	alert: "M12 8v5M12 16h.01M10.3 4.3 2.6 18a2 2 0 0 0 1.7 3h15.4a2 2 0 0 0 1.7-3L13.7 4.3a2 2 0 0 0-3.4 0Z",
	clock: "M12 7v5l3 2M12 21a9 9 0 1 0 0-18 9 9 0 0 0 0 18Z",
	mail: "M4 6h16v12H4zM4 7l8 6 8-6",
	lock: "M6 11h12v9H6zM8.5 11V8a3.5 3.5 0 0 1 7 0v3M12 15v2",
	calendar: "M4 6h16v14H4zM4 10h16M8 3v4M16 3v4",
	tag: "M4 4h7l9 9-7 7-9-9zM8 8h.01",
	close: "m6 6 12 12M18 6 6 18",
	minimize: "M6 12h12",
	eyeOff: "M3 3l18 18M10.6 6.1c.5-.1.9-.1 1.4-.1 6 0 9.5 6 9.5 6a17 17 0 0 1-2.6 3.3M6.6 6.6A17 17 0 0 0 2.5 12S6 18 12 18c1.6 0 3-.4 4.2-1M10 10a2.8 2.8 0 0 0 4 4",
	download: "M12 4v11M7 10l5 5 5-5M5 20h14",
	wrench: "M14.5 6.5a4 4 0 0 0 5 5L12 19a2.1 2.1 0 0 1-3-3l7.5-7.5a4 4 0 0 0-2-2ZM6 18h.01",
	refresh: "M20 11a8 8 0 0 0-14.8-4M4 4v4h4M4 13a8 8 0 0 0 14.8 4M20 20v-4h-4",
	search: "M11 18a7 7 0 1 0 0-14 7 7 0 0 0 0 14ZM20 20l-4-4",
	sort: "M4 7h16M4 12h11M4 17h6",
	filter: "M4 5h16l-6 8v6l-4-2v-4z",
	chevronDown: "m6 9 6 6 6-6",
	external: "M14 4h6v6M20 4l-9 9M18 14v5a1 1 0 0 1-1 1H5a1 1 0 0 1-1-1V7a1 1 0 0 1 1-1h5",
	logout: "M15 4h3a2 2 0 0 1 2 2v12a2 2 0 0 1-2 2h-3M10 16l4-4-4-4M14 12H4",
	devices: "M3 6h12v9H3zM6 18h6M17 9h4v10h-4z",
	history: "M4 12a8 8 0 1 0 2.4-5.7M4 4v4h4M12 8v4l3 2",
	edit: "M4 20h4L19 9l-4-4L4 16zM13 7l4 4",
	sliders: "M4 7h10M18 7h2M4 17h4M12 17h8M14 5v4M8 15v4",
	globe: "M12 21a9 9 0 1 0 0-18 9 9 0 0 0 0 18ZM3 12h18M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9c-2.5-2.5-3.5-5.5-3.5-9s1-6.5 3.5-9Z",
	shield: "M12 3 5 6v6c0 4 3 7.5 7 9 4-1.5 7-5 7-9V6z",
	trash: "M4 7h16M10 11v6M14 11v6M6 7l1 13h10l1-13M9 7V4h6v3",
} as const;

export type IconName = keyof typeof paths;

export function Icon({ name, className = "h-4 w-4", filled = false }: { name: IconName; className?: string; filled?: boolean }) {
	return (
		<svg viewBox="0 0 24 24" className={className} fill={filled ? "currentColor" : "none"} stroke="currentColor"
			strokeWidth={filled ? 0 : 1.8} strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
			<path d={paths[name]} />
		</svg>
	);
}
