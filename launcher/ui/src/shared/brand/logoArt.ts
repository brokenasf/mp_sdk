// Orvex RP logo as SVG markup: one source for the <Logo> component and scripts/build-logo.ts.
// Wordmark: ORVEX in heavy italic condensed caps, white, with a pink «RP» tag on its right shoulder.
// Mark: a white italic O on a pink rounded square (favicon, avatar, small places).
// The glyphs are outlines made by scripts/build-logo.ts into wordmark.json (no font at runtime).
import { palette } from "./palette.ts";

export interface Glyphs {
	d: string;
	width: number;
	height: number;
}

export interface Wordmark {
	name: Glyphs;
	tag: Glyphs;
	letter: Glyphs;
}

export interface LogoOptions {
	// Single colour (currentColor) for light backgrounds and print.
	mono?: boolean;
}

// The RP tag: its height as a share of the caps height, padding around the letters and the gap to the name.
const tagShare = 0.42;
const tagPadX = 0.5;
const tagPadY = 0.32;
const tagGap = 0.12;

const svgOpen = (w: number, h: number) =>
	`<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${w} ${h}" role="img" aria-label="Orvex RP">`;

const fmt = (n: number) => +n.toFixed(2);

function tagBox(word: Wordmark) {
	const capH = word.name.height;
	const h = capH * tagShare;
	const scale = (h / (1 + tagPadY * 2)) / word.tag.height;
	const textW = word.tag.width * scale;
	const textH = word.tag.height * scale;
	const w = textW + textH * tagPadX * 2;
	return { x: word.name.width + capH * tagGap, h, w, scale, textW, textH };
}

function wordBody(word: Wordmark, { mono = false }: LogoOptions): string {
	const tag = tagBox(word);
	const ink = mono ? "currentColor" : palette.cream;
	const tagFill = mono ? "none" : palette.pink;
	const tagStroke = mono ? ` stroke="currentColor" stroke-width="${fmt(tag.h * 0.08)}"` : "";
	const tagText = mono ? "currentColor" : palette.cream;
	return `<path d="${word.name.d}" fill="${ink}"/>`
		+ `<g transform="translate(${fmt(tag.x)} 0)">`
		+ `<rect width="${fmt(tag.w)}" height="${fmt(tag.h)}" rx="${fmt(tag.h * 0.2)}" fill="${tagFill}"${tagStroke}/>`
		+ `<path d="${word.tag.d}" fill="${tagText}" transform="translate(${fmt((tag.w - tag.textW) / 2)} ${fmt((tag.h - tag.textH) / 2)}) scale(${fmt(tag.scale * 1000) / 1000})"/>`
		+ `</g>`;
}

export function wordmarkSvg(word: Wordmark, options: LogoOptions = {}): string {
	const tag = tagBox(word);
	return svgOpen(fmt(tag.x + tag.w), word.name.height) + wordBody(word, options) + `</svg>`;
}

// The mark is square: the O sits centred, its height 62 % of the side.
export function markSvg(word: Wordmark, { mono = false }: LogoOptions = {}): string {
	const size = 100;
	const scale = (size * 0.62) / word.letter.height;
	const w = word.letter.width * scale;
	const h = word.letter.height * scale;
	const bg = mono ? "none" : palette.pink;
	const stroke = mono ? ` stroke="currentColor" stroke-width="6"` : "";
	return svgOpen(size, size)
		+ `<rect x="${mono ? 3 : 0}" y="${mono ? 3 : 0}" width="${mono ? 94 : 100}" height="${mono ? 94 : 100}" rx="22" fill="${bg}"${stroke}/>`
		+ `<path d="${word.letter.d}" fill="${mono ? "currentColor" : palette.cream}" transform="translate(${fmt((size - w) / 2)} ${fmt((size - h) / 2)}) scale(${fmt(scale * 1000) / 1000})"/>`
		+ `</svg>`;
}
