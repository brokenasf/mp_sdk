import { createContext, useContext, type ReactNode } from "react";
import type { Language } from "../api/protocol.ts";
import { ru, type Dictionary } from "./ru.ts";
import { en } from "./en.ts";

export type Lang = "ru" | "en";

const dictionaries: Record<Lang, Dictionary> = { ru, en };

// The launcher settings choose the language; empty follows the system (navigator.language).
export function resolveLang(setting: Language): Lang {
	if (setting) return setting;
	return navigator.language.toLowerCase().startsWith("ru") ? "ru" : "en";
}

const LangContext = createContext<{ lang: Lang; t: Dictionary } | null>(null);

export function LangProvider({ lang, children }: { lang: Lang; children: ReactNode }) {
	return <LangContext.Provider value={{ lang, t: dictionaries[lang] }}>{children}</LangContext.Provider>;
}

export function useLang() {
	const context = useContext(LangContext);
	if (!context) throw new Error("useLang outside LangProvider");
	return context;
}
