import type { Config } from "tailwindcss";
import { palette } from "./src/shared/brand/palette.ts";

// Brand palette and launcher surfaces.
export default {
	// The site's <Logo> carries its own classes.
	content: ["./index.html", "./src/**/*.{ts,tsx}"],
	theme: {
		extend: {
			colors: {
				...palette,
				panel: "#1a1a1a",	// the server and settings column
				row: "#222222",		// a server row, inputs
				raise: "#2c2c2c",	// PLAY and other quiet buttons
				online: "#2fd27a",	// the status dot of a server
				boost: "#7a3cff",	// the X2 badge
				wine: { 900: "#3a0f22", 950: "#24121a" },	// the online banner gradient
			},
			fontFamily: { body: ["Manrope", "sans-serif"] },
		},
	},
	plugins: [],
} satisfies Config;
