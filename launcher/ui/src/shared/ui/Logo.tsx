import { markSvg, wordmarkSvg, type LogoOptions, type Wordmark } from "../brand/logoArt.ts";
import wordmark from "../brand/wordmark.json";

const word = wordmark as Wordmark;

// The svg fills the height of its wrapper and keeps its proportions. It is sized with an inline style, not with Tailwind
// variant classes, because the launcher's Tailwind scans only the class names of its own files and this one is shared.
const fit = 'style="height:100%;width:auto"';

// The markup comes from shared/brand/logo.ts (no user input).
// The launcher imports this file directly (web/launcher/ui/src/shared/brand/logo.ts), so it keeps relative imports only.
export function Logo({ variant = "word", className = "", ...options }: { variant?: "word" | "mark"; className?: string } & LogoOptions) {
	const markup = variant === "mark" ? markSvg(word, options) : wordmarkSvg(word, options);
	return <span className={`block ${className}`} dangerouslySetInnerHTML={{ __html: markup.replace("<svg ", `<svg ${fit} `) }} />;
}
